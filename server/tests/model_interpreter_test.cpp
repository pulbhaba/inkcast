#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <doctest/doctest.h>

#include "interpret/model_interpreter.hpp"
#include "interpret/openai_chat_api.hpp"

namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace interpret = inkcast::interpret;
namespace protocol = inkcast::protocol;
using tcp = asio::ip::tcp;

struct Reply {
  http::status status;
  std::string body;
};

struct Received {
  std::string target;
  std::string authorization;
  std::string host;
  std::string body;
};

/** A model server on 127.0.0.1 that answers one connection per reply, in order, and records each request. */
class FakeModelServer {
 public:
  explicit FakeModelServer(std::vector<Reply> replies) : acceptor_(io_, {asio::ip::make_address("127.0.0.1"), 0}) {
    thread_ = std::thread([this, replies = std::move(replies)] {
      for (const auto& reply : replies) {
        tcp::socket socket(io_);
        acceptor_.accept(socket);
        beast::flat_buffer buffer;
        http::request<http::string_body> request;
        http::read(socket, buffer, request);
        received_.push_back({std::string(request.target()), std::string(request[http::field::authorization]),
                             std::string(request[http::field::host]), request.body()});
        http::response<http::string_body> response{reply.status, 11};
        response.set(http::field::content_type, "application/json");
        response.set("retry-after", "0");
        response.body() = reply.body;
        response.prepare_payload();
        http::write(socket, response);
        beast::error_code ignored;
        socket.shutdown(tcp::socket::shutdown_both, ignored);
      }
    });
  }
  ~FakeModelServer() {
    if (thread_.joinable()) {
      thread_.join();
    }
  }
  FakeModelServer(const FakeModelServer&) = delete;
  FakeModelServer& operator=(const FakeModelServer&) = delete;

  [[nodiscard]] interpret::Url url() const {
    return {.secure = false, .host = "127.0.0.1", .port = acceptor_.local_endpoint().port(), .path = "/v1"};
  }
  /** Waits for every reply to be sent, then gives the requests. */
  const std::vector<Received>& received() {
    thread_.join();
    return received_;
  }

 private:
  asio::io_context io_;
  tcp::acceptor acceptor_;
  std::vector<Received> received_;
  std::thread thread_;
};

const std::string answer =
    R"({"choices":[{"message":{"content":"{\"actions\":[{\"type\":\"text\",\"regionIds\":[\"1\"],\"text\":\"DB\"}]}"},"finish_reason":"stop"}]})";

interpret::ModelInterpreter interpreter_for(const FakeModelServer& server, std::string key, std::string effort = {}) {
  return interpret::ModelInterpreter(
      std::make_unique<interpret::OpenAiChatApi>(std::move(key), "llava", "Ollama", std::move(effort)),
                                     {.base = server.url(), .timeout = std::chrono::seconds(5), .max_retries = 2});
}

const interpret::InterpretInput input = {
    .marked_jpeg = {0xFF, 0xD8}, .regions = {{1, {0, 0, 10, 10}, 30, {}, {}}}, .new_ink = {}, .board = {}};

}  // namespace

TEST_CASE("a local server is asked over plain HTTP, after an overload is retried") {
  FakeModelServer server({{http::status::service_unavailable, R"({"error":{"message":"loading model"}})"},
                          {http::status::ok, answer}});
  auto interpreter = interpreter_for(server, "");
  const auto actions = interpreter.interpret(input);
  REQUIRE(actions.size() == 1);
  CHECK(std::get<protocol::TextAction>(actions[0]).text == "DB");

  const auto& received = server.received();
  REQUIRE(received.size() == 2);
  CHECK(received[1].target == "/v1/chat/completions");
  CHECK(received[1].authorization.empty());
  CHECK(received[1].host == "127.0.0.1:" + std::to_string(server.url().port));
}

TEST_CASE("a bad key is not retried, and its error names the provider") {
  FakeModelServer server({{http::status::unauthorized, R"({"error":{"type":"auth","message":"bad key"}})"}});
  auto interpreter = interpreter_for(server, "sk-wrong");
  CHECK_THROWS_WITH_AS((void)interpreter.interpret(input), "Ollama answered HTTP 401 auth: bad key", interpret::InterpretError);
  const auto& received = server.received();
  REQUIRE(received.size() == 1);
  CHECK(received[0].authorization == "Bearer sk-wrong");
}

TEST_CASE("a model that rejects reasoning_effort is asked again at once without it, outside the retries") {
  FakeModelServer server({{http::status::bad_request, R"({"error":{"message":"Unrecognized request argument supplied: reasoning_effort"}})"},
                          {http::status::ok, answer}});
  auto interpreter = interpret::ModelInterpreter(
      std::make_unique<interpret::OpenAiChatApi>("", "llava", "Ollama", "low"),
      {.base = server.url(), .timeout = std::chrono::seconds(5), .max_retries = 0});
  CHECK(interpreter.interpret(input).size() == 1);
  const auto& received = server.received();
  REQUIRE(received.size() == 2);
  CHECK(received[0].body.find("\"reasoning_effort\":\"low\"") != std::string::npos);
  CHECK(received[1].body.find("reasoning_effort") == std::string::npos);
}

TEST_CASE("only rate limits, server errors and overloads are retried, after retry-after or a backoff") {
  for (const int status : {429, 500, 502, 503, 504, 529}) {
    CHECK(interpret::is_retryable_status(status));
  }
  for (const int status : {400, 401, 403, 404, 413}) {
    CHECK_FALSE(interpret::is_retryable_status(status));
  }
  CHECK(interpret::retry_delay("7", 0) == std::chrono::seconds(7));
  CHECK(interpret::retry_delay("3600", 0) == std::chrono::seconds(60));
  CHECK(interpret::retry_delay("", 0) == std::chrono::seconds(1));
  CHECK(interpret::retry_delay("soon", 1) == std::chrono::seconds(2));
}
