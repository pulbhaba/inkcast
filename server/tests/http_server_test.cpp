#include <memory>
#include <optional>
#include <string>
#include <thread>

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "http/http_server.hpp"
#include "interpret/null_interpreter.hpp"

namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
using tcp = asio::ip::tcp;

/** A server on a free localhost port, running on its own thread for the length of a test. */
class RunningServer {
 public:
  RunningServer()
      : hub_(io_.get_executor(), std::make_unique<inkcast::interpret::NullInterpreter>(), std::nullopt),
        server_(io_, {asio::ip::make_address("127.0.0.1"), 0}, hub_) {
    server_.start();
    thread_ = std::thread([this] { io_.run(); });
  }
  RunningServer(const RunningServer&) = delete;
  RunningServer& operator=(const RunningServer&) = delete;
  RunningServer(RunningServer&&) = delete;
  RunningServer& operator=(RunningServer&&) = delete;
  ~RunningServer() {
    io_.stop();
    thread_.join();
  }

  [[nodiscard]] beast::http::response<beast::http::string_body> get(const std::string& target) const {
    asio::io_context client_io;
    beast::tcp_stream stream(client_io);
    stream.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), server_.port()));
    beast::http::request<beast::http::empty_body> request{beast::http::verb::get, target, 11};
    request.set(beast::http::field::host, "localhost");
    beast::http::write(stream, request);
    beast::flat_buffer buffer;
    beast::http::response<beast::http::string_body> response;
    beast::http::read(stream, buffer, response);
    return response;
  }

 private:
  asio::io_context io_;
  inkcast::session::SessionHub hub_;
  inkcast::http::HttpServer server_;
  std::thread thread_;
};

}  // namespace

TEST_CASE("a started server answers /health, the embedded viewer and 404") {
  const RunningServer server;

  const auto health = server.get("/health");
  CHECK(health.result() == beast::http::status::ok);
  CHECK(nlohmann::json::parse(health.body()) == nlohmann::json{{"status", "ok"}, {"version", INKCAST_VERSION}});

  const auto index = server.get("/");
  CHECK(index.result() == beast::http::status::ok);
  CHECK(index[beast::http::field::content_type] == "text/html; charset=utf-8");
  CHECK(index.body().find("<div id=\"root\">") != std::string::npos);

  CHECK(server.get("/missing.js").result() == beast::http::status::not_found);
  CHECK(server.get("/frame.jpg").result() == beast::http::status::not_found);
}
