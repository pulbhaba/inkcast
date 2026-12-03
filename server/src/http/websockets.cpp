#include "http/websockets.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include <boost/asio/as_tuple.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>

#include "protocol/frame_message.hpp"
#include "protocol/json.hpp"
#include "util/overloaded.hpp"

namespace inkcast::http {
namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;

constexpr auto use_tuple = asio::as_tuple(asio::use_awaitable);
/** Viewer messages are a few bytes; anything much bigger isn't one. */
constexpr std::size_t max_viewer_message_bytes = 64 * 1024;

/** Sets the server's timeouts and message limit, then completes the handshake; false if it failed. */
asio::awaitable<bool> accept(WebSocket& socket, const Request& upgrade, std::size_t max_message_bytes) {
  beast::get_lowest_layer(socket).expires_never();
  socket.set_option(websocket::stream_base::timeout::suggested(beast::role_type::server));
  socket.set_option(websocket::stream_base::decorator(
      [](websocket::response_type& response) { response.set(beast::http::field::server, "inkcast/" INKCAST_VERSION); }));
  socket.read_message_max(max_message_bytes);
  const auto [error] = co_await socket.async_accept(upgrade, use_tuple);
  co_return !error;
}

/** Closes the connection for breaking the protocol; the details go to the log, as a close reason is short. */
asio::awaitable<void> refuse(WebSocket& socket, std::string_view endpoint, const std::string& problem) {
  std::clog << "inkcast: closed a " << endpoint << " connection: " << problem << '\n';
  co_await socket.async_close(websocket::close_reason(websocket::close_code::policy_error, "protocol error"), use_tuple);
}

class PhoneSocket final : public session::PhoneLink, public std::enable_shared_from_this<PhoneSocket> {
 public:
  explicit PhoneSocket(WebSocket socket) : socket_(std::move(socket)) {}

  WebSocket& socket() { return socket_; }

  void close() override {
    // A close may run alongside the read that serve_phone keeps pending; that read then ends.
    socket_.async_close(websocket::close_reason(websocket::close_code::normal, "another phone connected"),
                        [self = shared_from_this()](const beast::error_code&) {});
  }

 private:
  WebSocket socket_;
};

/** Writes queued messages one at a time, as a WebSocket allows only one write in flight. */
class BrowserSocket final : public session::BrowserLink, public std::enable_shared_from_this<BrowserSocket> {
 public:
  explicit BrowserSocket(WebSocket socket) : socket_(std::move(socket)) {}

  WebSocket& socket() { return socket_; }

  void send(std::string message) override {
    if (closed_) {
      return;
    }
    outbox_.push_back(std::move(message));
    if (outbox_.size() == 1) {
      asio::co_spawn(socket_.get_executor(), write_outbox(shared_from_this()), asio::detached);
    }
  }

  void mark_closed() { closed_ = true; }

 private:
  static asio::awaitable<void> write_outbox(std::shared_ptr<BrowserSocket> self) {
    while (!self->outbox_.empty()) {
      const auto [error, written] = co_await self->socket_.async_write(asio::buffer(self->outbox_.front()), use_tuple);
      if (error) {
        self->closed_ = true;
        self->outbox_.clear();
        co_return;
      }
      self->outbox_.pop_front();
    }
  }

  WebSocket socket_;
  std::deque<std::string> outbox_;
  bool closed_ = false;
};

}  // namespace

asio::awaitable<void> serve_phone(WebSocket socket, Request upgrade, session::SessionHub& hub) {
  const auto phone = std::make_shared<PhoneSocket>(std::move(socket));
  WebSocket& ws = phone->socket();
  if (!co_await accept(ws, upgrade, protocol::max_frame_message_bytes)) {
    co_return;
  }
  bool greeted = false;
  std::string problem;
  beast::flat_buffer buffer;
  while (problem.empty()) {
    buffer.clear();
    // Over the size limit, the read fails and Beast closes the connection with "message too big".
    const auto [read_error, read_bytes] = co_await ws.async_read(buffer, use_tuple);
    if (read_error) {
      break;
    }
    const auto data = buffer.cdata();
    if (ws.got_binary()) {
      auto frame = protocol::decode_frame(std::span(static_cast<const std::uint8_t*>(data.data()), data.size()));
      if (const auto* error = std::get_if<protocol::ParseError>(&frame)) {
        problem = error->message;
      } else if (!greeted) {
        problem = "hello comes first";
      } else {
        hub.phone_frame(*phone, std::get<protocol::FrameMessage>(std::move(frame)));
      }
      continue;
    }
    const auto message = protocol::parse<protocol::PhoneMessage>(std::string_view(static_cast<const char*>(data.data()), data.size()));
    if (const auto* error = std::get_if<protocol::ParseError>(&message)) {
      problem = error->message;
      continue;
    }
    problem = std::visit(Overloaded{
                             [&](const protocol::HelloMessage&) {
                               // Until pairing arrives in milestone 5, any pairing token is taken.
                               greeted = true;
                               hub.phone_hello(phone);
                               return std::string();
                             },
                             [&](const protocol::HeartbeatMessage& heartbeat) {
                               if (!greeted) {
                                 return std::string("hello comes first");
                               }
                               hub.phone_heartbeat(*phone, heartbeat);
                               return std::string();
                             },
                             [](const protocol::FrameHeader&) { return std::string("a frame is a binary message"); },
                         },
                         std::get<protocol::PhoneMessage>(message));
  }
  if (!problem.empty()) {
    co_await refuse(ws, "phone", problem);
  }
  if (greeted) {
    hub.phone_closed(*phone);
  }
}

asio::awaitable<void> serve_board(WebSocket socket, Request upgrade, session::SessionHub& hub) {
  const auto browser = std::make_shared<BrowserSocket>(std::move(socket));
  WebSocket& ws = browser->socket();
  if (!co_await accept(ws, upgrade, max_viewer_message_bytes)) {
    co_return;
  }
  ws.text(true);
  hub.browser_connected(browser);
  beast::flat_buffer buffer;
  for (;;) {
    buffer.clear();
    const auto [read_error, read_bytes] = co_await ws.async_read(buffer, use_tuple);
    if (read_error) {
      break;
    }
    const auto message = protocol::parse<protocol::ViewerMessage>(beast::buffers_to_string(buffer.cdata()));
    if (const auto* error = std::get_if<protocol::ParseError>(&message)) {
      std::clog << "inkcast: ignored a viewer message: " << error->message << '\n';
      continue;
    }
    hub.viewer_message(*browser, std::get<protocol::ViewerMessage>(message));
  }
  browser->mark_closed();
  hub.browser_closed(*browser);
}

}  // namespace inkcast::http
