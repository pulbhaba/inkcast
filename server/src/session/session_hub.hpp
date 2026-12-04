#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boost/asio/any_io_executor.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/thread_pool.hpp>

#include "board/board_store.hpp"
#include "collect/collector.hpp"
#include "image/image.hpp"
#include "interpret/vision_interpreter.hpp"
#include "protocol/browser_message.hpp"
#include "protocol/frame_message.hpp"
#include "protocol/phone_message.hpp"
#include "protocol/viewer_message.hpp"
#include "session/frame_pipeline.hpp"
#include "session/latest_frame_slot.hpp"

namespace inkcast::session {

/** A browser on `/board`, as the hub sees it. */
class BrowserLink {
 public:
  virtual ~BrowserLink() = default;
  /** Queues one text message; never blocks. */
  virtual void send(std::string message) = 0;
};

/** The phone on `/phone`, as the hub sees it. */
class PhoneLink {
 public:
  virtual ~PhoneLink() = default;
  /** Ends the connection, because a newer phone took over. */
  virtual void close() = 0;
};

/**
 * The one drawing session: the phone that feeds it, the browsers that watch it, and the board.
 * Frames go through the latest-frame slot to a worker thread, so the network thread never waits for
 * image processing or the model, and one frame (so one model call) is processed at a time. Every
 * member function runs on the executor's thread, which must be a single thread.
 */
class SessionHub {
 public:
  /**
   * `notice`, if any, is a warning each browser gets when it connects, such as running without a model.
   * With a `collector` (`--collect`), every new region's drawing is saved, on a thread of its own.
   */
  SessionHub(boost::asio::any_io_executor executor, std::unique_ptr<interpret::VisionInterpreter> interpreter,
             std::optional<std::string> notice, std::unique_ptr<collect::Collector> collector = nullptr);
  SessionHub(const SessionHub&) = delete;
  SessionHub& operator=(const SessionHub&) = delete;
  SessionHub(SessionHub&&) = delete;
  SessionHub& operator=(SessionHub&&) = delete;
  /** Waits for the frame being processed, if any, and for drawings still being saved. */
  ~SessionHub();

  /** Sends the browser the board, then the status. */
  void browser_connected(const std::shared_ptr<BrowserLink>& browser);
  void browser_closed(const BrowserLink& browser);
  void viewer_message(BrowserLink& browser, const protocol::ViewerMessage& message);

  /** The phone said hello; it replaces any phone connected before. */
  void phone_hello(const std::shared_ptr<PhoneLink>& phone);
  void phone_heartbeat(const PhoneLink& phone, const protocol::HeartbeatMessage& heartbeat);
  void phone_frame(const PhoneLink& phone, protocol::FrameMessage frame);
  void phone_closed(const PhoneLink& phone);

  /** The last accepted page as the phone sent it, for `GET /frame.jpg`; empty until a frame is accepted. */
  [[nodiscard]] std::shared_ptr<const image::Bytes> latest_frame() const { return latest_frame_; }

 private:
  void process_next_frame();
  void frame_processed(std::uint64_t sheet, std::int64_t seq, std::shared_ptr<const image::Bytes> jpeg,
                       FrameResult result);
  void collect(std::int64_t seq, Planned& planned);
  void watch_heartbeats();
  void publish_status();
  void broadcast(const protocol::BrowserMessage& message);
  [[nodiscard]] std::string initial_state() const;

  boost::asio::any_io_executor executor_;
  std::unique_ptr<interpret::VisionInterpreter> interpreter_;
  std::optional<std::string> notice_;
  std::unique_ptr<collect::Collector> collector_;
  FramePipeline pipeline_;
  board::BoardStore store_;
  PageMemory memory_;
  LatestFrameSlot slot_;
  bool processing_ = false;
  /** Goes up on every clear, so a frame that was processing during one is dropped. */
  std::uint64_t sheet_ = 0;
  std::shared_ptr<const image::Bytes> latest_frame_;

  std::vector<std::shared_ptr<BrowserLink>> browsers_;
  std::shared_ptr<PhoneLink> phone_;
  /** The phone clock's offset from ours (plus the shortest network delay), from heartbeats. */
  std::optional<std::int64_t> clock_offset_ms_;
  boost::asio::steady_timer heartbeat_timer_;
  protocol::StatusMessage status_;
  std::string sent_status_;

  /** Declared last, so they are joined before the members their work uses are destroyed. */
  boost::asio::thread_pool worker_{1};
  /** Saves collected drawings, so writing them never holds up a frame. */
  boost::asio::thread_pool collect_worker_{1};
};

}  // namespace inkcast::session
