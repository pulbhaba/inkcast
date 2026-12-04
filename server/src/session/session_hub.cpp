#include "session/session_hub.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <utility>
#include <variant>

#include <boost/asio/post.hpp>

#include "protocol/json.hpp"
#include "util/overloaded.hpp"

namespace inkcast::session {

namespace {

namespace asio = boost::asio;
using namespace protocol;

/** The phone sends a heartbeat every 5 s; three missed ones mean it is gone. */
constexpr auto heartbeat_timeout = std::chrono::seconds(15);

std::int64_t unix_ms(std::chrono::system_clock::time_point time) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
}

}  // namespace

SessionHub::SessionHub(asio::any_io_executor executor, std::unique_ptr<interpret::VisionInterpreter> interpreter,
                       std::optional<std::string> notice, std::unique_ptr<collect::Collector> collector)
    : executor_(std::move(executor)),
      interpreter_(std::move(interpreter)),
      notice_(std::move(notice)),
      collector_(std::move(collector)),
      heartbeat_timer_(executor_),
      sent_status_(serialise(BrowserMessage{status_})) {}

SessionHub::~SessionHub() {
  worker_.join();
  collect_worker_.join();
}

// Browsers

void SessionHub::browser_connected(const std::shared_ptr<BrowserLink>& browser) {
  browsers_.push_back(browser);
  browser->send(initial_state());
  browser->send(sent_status_);
  if (notice_) {
    browser->send(serialise(BrowserMessage{WarningMessage{*notice_}}));
  }
}

void SessionHub::browser_closed(const BrowserLink& browser) {
  std::erase_if(browsers_, [&browser](const auto& candidate) { return candidate.get() == &browser; });
}

void SessionHub::viewer_message(BrowserLink& browser, const ViewerMessage& message) {
  std::visit(Overloaded{
                 [this, &browser](const RequestStateMessage&) { browser.send(initial_state()); },
                 [this](const ClearMessage&) {
                   // A new sheet: whatever is waiting or processing belongs to the old one.
                   store_.reset();
                   memory_ = {};
                   ++sheet_;
                   (void)slot_.take();
                   broadcast(InitialStateMessage{store_.current()});
                 },
             },
             message);
}

// The phone

void SessionHub::phone_hello(const std::shared_ptr<PhoneLink>& phone) {
  if (phone_ != nullptr && phone_ != phone) {
    phone_->close();
  }
  phone_ = phone;
  clock_offset_ms_.reset();
  status_.phone = PhoneState::connected;
  watch_heartbeats();
  publish_status();
}

void SessionHub::phone_heartbeat(const PhoneLink& phone, const HeartbeatMessage& heartbeat) {
  if (&phone != phone_.get()) {
    return;
  }
  // The smallest difference seen is the clock offset plus the quickest trip over the network.
  const std::int64_t offset = unix_ms(std::chrono::system_clock::now()) - heartbeat.sent_at;
  clock_offset_ms_ = clock_offset_ms_ ? std::min(*clock_offset_ms_, offset) : offset;
  status_.phone = PhoneState::connected;
  watch_heartbeats();
  publish_status();
}

void SessionHub::phone_frame(const PhoneLink& phone, FrameMessage frame) {
  if (&phone != phone_.get()) {
    return;
  }
  slot_.put(Frame{.header = frame.header, .jpeg = std::move(frame.jpeg), .received_at = std::chrono::system_clock::now()});
  process_next_frame();
}

void SessionHub::phone_closed(const PhoneLink& phone) {
  if (&phone != phone_.get()) {
    return;
  }
  phone_.reset();
  heartbeat_timer_.cancel();
  status_.phone = PhoneState::disconnected;
  publish_status();
}

void SessionHub::watch_heartbeats() {
  heartbeat_timer_.expires_after(heartbeat_timeout);
  heartbeat_timer_.async_wait([this](const boost::system::error_code& error) {
    if (!error) {
      status_.phone = PhoneState::disconnected;
      publish_status();
    }
  });
}

// Frames

void SessionHub::process_next_frame() {
  if (processing_) {
    return;
  }
  auto frame = slot_.take();
  if (!frame) {
    return;
  }
  processing_ = true;
  status_.stage = Stage::processing_image;
  status_.timings = Timings{};
  if (clock_offset_ms_) {
    const auto captured = static_cast<double>(frame->header.captured_at + *clock_offset_ms_);
    status_.timings.capture_to_server_ms = std::max(0.0, static_cast<double>(unix_ms(frame->received_at)) - captured);
  }
  publish_status();
  auto jpeg = std::make_shared<const image::Bytes>(std::move(frame->jpeg));
  asio::post(worker_, [this, jpeg, memory = memory_, board = store_.current(), sheet = sheet_, seq = frame->header.seq] {
    const auto interpreting = [this, sheet](double image_processing_ms) {
      asio::post(executor_, [this, sheet, image_processing_ms] {
        if (sheet == sheet_) {
          status_.stage = Stage::interpreting;
          status_.timings.image_processing_ms = image_processing_ms;
          publish_status();
        }
      });
    };
    auto result = pipeline_.run(*jpeg, memory, board, *interpreter_, interpreting);
    asio::post(executor_, [this, sheet, seq, jpeg, result = std::move(result)]() mutable {
      frame_processed(sheet, seq, jpeg, std::move(result));
    });
  });
}

void SessionHub::frame_processed(std::uint64_t sheet, std::int64_t seq, std::shared_ptr<const image::Bytes> jpeg,
                                 FrameResult result) {
  processing_ = false;
  status_.stage = Stage::idle;
  if (sheet == sheet_) {
    status_.timings.image_processing_ms = result.image_processing_ms;
    status_.timings.interpreting_ms = result.interpreting_ms;
    std::visit(Overloaded{
                   [this](const Unreadable& unreadable) {
                     broadcast(WarningMessage{"A frame from the phone was not a readable JPEG: " + unreadable.message});
                   },
                   [](const Skipped&) {},
                   [this](const InterpretFailed& failed) {
                     broadcast(WarningMessage{"The model gave no usable answer (" + failed.message +
                                              "); the next frame will try again."});
                   },
                   [this, seq, &jpeg](Planned& planned) {
                     for (const auto& reason : planned.plan.skipped) {
                       std::clog << "inkcast: skipped an action, " << reason << '\n';
                     }
                     if (!planned.plan.ops.empty()) {
                       broadcast(store_.apply(std::move(planned.plan.ops)));
                     }
                     latest_frame_ = std::move(jpeg);
                     collect(seq, planned);
                   },
               },
               result.outcome);
    if (result.memory) {
      memory_ = std::move(*result.memory);
    }
  }
  publish_status();
  process_next_frame();
}

void SessionHub::collect(std::int64_t seq, Planned& planned) {
  if (collector_ == nullptr) {
    return;
  }
  // The page and regions move to the collecting thread; the board is already updated.
  asio::post(collect_worker_, [collector = collector_.get(), seq, page = std::move(planned.page),
                               regions = std::move(planned.regions)] { (void)collector->save(seq, page, regions); });
}

// Sending

void SessionHub::publish_status() {
  auto status = serialise(BrowserMessage{status_});
  if (status == sent_status_) {
    return;
  }
  sent_status_ = std::move(status);
  for (const auto& browser : browsers_) {
    browser->send(sent_status_);
  }
}

void SessionHub::broadcast(const BrowserMessage& message) {
  const auto text = serialise(message);
  for (const auto& browser : browsers_) {
    browser->send(text);
  }
}

std::string SessionHub::initial_state() const { return serialise(BrowserMessage{InitialStateMessage{store_.current()}}); }

}  // namespace inkcast::session
