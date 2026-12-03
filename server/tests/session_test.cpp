#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <doctest/doctest.h>

#include "fixtures.hpp"
#include "http/http_server.hpp"
#include "protocol/frame_message.hpp"
#include "protocol/json.hpp"
#include "session/session_hub.hpp"

namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
namespace protocol = inkcast::protocol;
using tcp = asio::ip::tcp;

constexpr auto timeout = std::chrono::seconds(10);

/** Stands in for the model: every new region is a rectangle labelled "API". */
class RectangleInterpreter : public inkcast::interpret::VisionInterpreter {
 public:
  std::vector<protocol::AiAction> interpret(const inkcast::interpret::InterpretInput& input) override {
    std::vector<protocol::AiAction> actions;
    for (const auto& region : input.regions) {
      actions.emplace_back(protocol::ShapeAction{.region_ids = {protocol::RegionId{std::to_string(region.number)}},
                                                 .kind = protocol::ShapeKind::rectangle,
                                                 .text = "API"});
    }
    return actions;
  }
};

/** The whole server, hub included, on a free localhost port and its own thread. */
class TestServer {
 public:
  TestServer()
      : hub_(io_.get_executor(), std::make_unique<RectangleInterpreter>(), std::nullopt),
        server_(io_, {asio::ip::make_address("127.0.0.1"), 0}, hub_) {
    server_.start();
    thread_ = std::thread([this] { io_.run(); });
  }
  TestServer(const TestServer&) = delete;
  TestServer& operator=(const TestServer&) = delete;
  TestServer(TestServer&&) = delete;
  TestServer& operator=(TestServer&&) = delete;
  ~TestServer() {
    io_.stop();
    thread_.join();
  }

  [[nodiscard]] std::uint16_t port() const { return server_.port(); }

 private:
  asio::io_context io_;
  inkcast::session::SessionHub hub_;
  inkcast::http::HttpServer server_;
  std::thread thread_;
};

/** A WebSocket client whose every read and write gives up after `timeout`, so a broken server fails the test instead of hanging it. */
class Client {
 public:
  Client(std::uint16_t port, const char* path) : socket_(io_) {
    beast::get_lowest_layer(socket_).connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), port));
    socket_.handshake("localhost", path);
  }

  beast::error_code send(const std::string& text) {
    socket_.text(true);
    return write(asio::buffer(text));
  }

  beast::error_code send(const std::vector<std::uint8_t>& bytes) {
    socket_.binary(true);
    return write(asio::buffer(bytes));
  }

  /** The next message, or empty when the connection ended or timed out. */
  std::optional<std::string> receive() {
    beast::flat_buffer buffer;
    beast::error_code result;
    beast::get_lowest_layer(socket_).expires_after(timeout);
    socket_.async_read(buffer, [&result](beast::error_code error, std::size_t) { result = error; });
    io_.restart();
    io_.run();
    error_ = result;
    return result ? std::nullopt : std::optional(beast::buffers_to_string(buffer.cdata()));
  }

  /** Skips other browser messages, such as status changes, until one of type `Message` arrives. */
  template <class Message>
  Message receive_browser_message() {
    for (int skipped = 0; skipped < 50; ++skipped) {
      const auto text = receive();
      REQUIRE_MESSAGE(text.has_value(), error_.message());
      auto parsed = protocol::parse<protocol::BrowserMessage>(*text);
      REQUIRE(std::holds_alternative<protocol::BrowserMessage>(parsed));
      auto& message = std::get<protocol::BrowserMessage>(parsed);
      if (auto* wanted = std::get_if<Message>(&message)) {
        return std::move(*wanted);
      }
    }
    FAIL("no such message among the next 50");
    return {};
  }

  [[nodiscard]] beast::error_code error() const { return error_; }
  [[nodiscard]] websocket::close_reason close_reason() const { return socket_.reason(); }

 private:
  beast::error_code write(asio::const_buffer buffer) {
    beast::error_code result;
    beast::get_lowest_layer(socket_).expires_after(timeout);
    socket_.async_write(buffer, [&result](beast::error_code error, std::size_t) { result = error; });
    io_.restart();
    io_.run();
    return result;
  }

  asio::io_context io_;
  websocket::stream<beast::tcp_stream> socket_;
  beast::error_code error_;
};

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string phone_message(const protocol::PhoneMessage& message) { return protocol::serialise(message); }

std::vector<std::uint8_t> frame(std::int64_t seq, const char* fixture) {
  return protocol::encode_frame({.seq = seq, .captured_at = now_ms()}, inkcast::test::fixture_jpeg(fixture));
}

beast::http::response<beast::http::string_body> get(std::uint16_t port, const char* target) {
  asio::io_context io;
  beast::tcp_stream stream(io);
  stream.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), port));
  beast::http::request<beast::http::empty_body> request{beast::http::verb::get, target, 11};
  request.set(beast::http::field::host, "localhost");
  beast::http::write(stream, request);
  beast::flat_buffer buffer;
  beast::http::response<beast::http::string_body> response;
  beast::http::read(stream, buffer, response);
  return response;
}

}  // namespace

TEST_CASE("frames from the phone reach the browser as patches, and clear starts a new sheet") {
  const TestServer server;
  Client browser(server.port(), "/board");
  CHECK(browser.receive_browser_message<protocol::InitialStateMessage>().board.revision == 0);
  CHECK(browser.receive_browser_message<protocol::StatusMessage>().phone == protocol::PhoneState::waiting_for_phone);
  CHECK(get(server.port(), "/frame.jpg").result() == beast::http::status::not_found);

  Client phone(server.port(), "/phone");
  REQUIRE_FALSE(phone.send(phone_message(protocol::HelloMessage{"lan"})).failed());
  REQUIRE_FALSE(phone.send(phone_message(protocol::HeartbeatMessage{now_ms()})).failed());
  REQUIRE_FALSE(phone.send(frame(1, "01-clean.jpg")).failed());
  REQUIRE_FALSE(phone.send(frame(2, "03-rectangle.jpg")).failed());

  const auto patch = browser.receive_browser_message<protocol::PatchMessage>();
  CHECK(patch.revision == 1);
  REQUIRE(patch.ops.size() == 1);
  const auto& shape = std::get<protocol::ShapeObject>(std::get<protocol::CreateObjectOp>(patch.ops[0]).object);
  CHECK(shape.id.value == "o1");
  CHECK(shape.kind == protocol::ShapeKind::rectangle);
  CHECK(shape.text == "API");
  CHECK(shape.region_ids.at(0).value == "1");

  const auto accepted = get(server.port(), "/frame.jpg");
  CHECK(accepted.result() == beast::http::status::ok);
  CHECK(accepted.body().size() == inkcast::test::fixture_jpeg("03-rectangle.jpg").size());

  REQUIRE_FALSE(browser.send(R"({"type":"requestState"})").failed());
  const auto state = browser.receive_browser_message<protocol::InitialStateMessage>();
  CHECK(state.board.revision == 1);
  CHECK(state.board.objects.size() == 1);

  REQUIRE_FALSE(browser.send(R"({"type":"clear"})").failed());
  const auto cleared = browser.receive_browser_message<protocol::InitialStateMessage>();
  CHECK(cleared.board.revision == 2);
  CHECK(cleared.board.objects.empty());
}

TEST_CASE("a binary message over 1 MiB from the phone is refused") {
  const TestServer server;
  Client phone(server.port(), "/phone");
  REQUIRE_FALSE(phone.send(phone_message(protocol::HelloMessage{"lan"})).failed());
  (void)phone.send(std::vector<std::uint8_t>(protocol::max_frame_message_bytes + 1));
  CHECK_FALSE(phone.receive().has_value());
  CHECK(phone.error() == websocket::error::closed);
  CHECK(phone.close_reason().code == websocket::close_code::too_big);
}
