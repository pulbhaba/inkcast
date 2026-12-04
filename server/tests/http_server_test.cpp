#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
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
#include "temp_dir.hpp"

namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
using tcp = asio::ip::tcp;

/** A server on a free localhost port, running on its own thread for the length of a test. */
class RunningServer {
 public:
  explicit RunningServer(const std::optional<std::filesystem::path>& collect_dir = std::nullopt)
      : hub_(io_.get_executor(), std::make_unique<inkcast::interpret::NullInterpreter>(), std::nullopt),
        server_(io_, {asio::ip::make_address("127.0.0.1"), 0}, hub_, collect_dir) {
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
    return send(beast::http::verb::get, target, "");
  }

  [[nodiscard]] beast::http::response<beast::http::string_body> send(beast::http::verb verb, const std::string& target,
                                                                     const std::string& body) const {
    asio::io_context client_io;
    beast::tcp_stream stream(client_io);
    stream.connect(tcp::endpoint(asio::ip::make_address("127.0.0.1"), server_.port()));
    beast::http::request<beast::http::string_body> request{verb, target, 11};
    request.set(beast::http::field::host, "localhost");
    if (verb != beast::http::verb::get) {
      request.set(beast::http::field::content_type, "application/json");
      request.body() = body;
      request.prepare_payload();
    }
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

namespace {

std::string read_text(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  std::ostringstream content;
  content << stream.rdbuf();
  return content.str();
}

/** The protocol's example drawing, with stand-in pictures, collected in `dir`. */
void write_example_drawing(const std::filesystem::path& dir) {
  const auto folder = dir / "20261204-100432";
  std::filesystem::create_directories(folder);
  std::filesystem::copy_file(std::filesystem::path{INKCAST_PROTOCOL_EXAMPLES_DIR} / "drawing" / "drawing.json",
                             folder / "0007-r12.json");
  std::ofstream(folder / "0007-r12.jpg", std::ios::binary) << "jpeg";
  std::ofstream(folder / "0007-r12.png", std::ios::binary) << "png";
  std::ofstream(dir / "secret.json", std::ios::binary) << "{}";
}

nlohmann::json label_body(const std::string& drawing, const std::string& label) {
  return {{"format", "inkcast-label"}, {"version", 1}, {"drawing", drawing}, {"label", label},
          {"labelledAt", "2026-12-04T00:20:13Z"}};
}

}  // namespace

TEST_CASE("with --collect the server lists drawings, serves their files and saves labels") {
  const inkcast::test::TempDir dir;
  write_example_drawing(dir.path());
  const RunningServer server(dir.path());
  using beast::http::status;
  using beast::http::verb;

  const auto page = server.get("/label");
  CHECK(page.result() == status::ok);
  CHECK(page.body().find("<div id=\"root\">") != std::string::npos);

  const auto listed = server.get("/api/drawings");
  CHECK(listed.result() == status::ok);
  CHECK(nlohmann::json::parse(listed.body()) ==
        nlohmann::json::parse(R"({"drawings": [{"id": "20261204-100432/0007-r12", "label": null}]})"));

  const auto file = server.get("/api/drawings/20261204-100432/0007-r12.json");
  CHECK(file.result() == status::ok);
  CHECK(file[beast::http::field::content_type] == "application/json");
  CHECK(file.body() == read_text(dir.path() / "20261204-100432" / "0007-r12.json"));
  CHECK(server.get("/api/drawings/20261204-100432/0007-r12.png")[beast::http::field::content_type] == "image/png");
  CHECK(server.get("/api/drawings/20261204-100432/0007-r12.label.json").result() == status::not_found);

  auto label = label_body("20261204-100432/0007-r12", "ellipse");
  label["note"] = "a ring";
  CHECK(server.send(verb::put, "/api/drawings/20261204-100432/0007-r12/label", label.dump()).result() == status::no_content);
  CHECK(nlohmann::json::parse(read_text(dir.path() / "20261204-100432" / "0007-r12.label.json")) == label);
  CHECK(nlohmann::json::parse(server.get("/api/drawings").body())["drawings"][0]["label"] == "ellipse");
  CHECK(server.get("/api/drawings/20261204-100432/0007-r12.label.json").result() == status::ok);

  const std::string put_target = "/api/drawings/20261204-100432/0007-r12/label";
  CHECK(server.send(verb::put, put_target, label_body("20261204-100432/0007-r12", "blob").dump()).result() ==
        status::bad_request);
  CHECK(server.send(verb::put, put_target, label_body("20261204-100432/0008-r12", "ellipse").dump()).result() ==
        status::bad_request);
  CHECK(server.send(verb::put, put_target, "not json").result() == status::bad_request);
  auto extra = label_body("20261204-100432/0007-r12", "ellipse");
  extra["kind"] = "ellipse";
  CHECK(server.send(verb::put, put_target, extra.dump()).result() == status::bad_request);
  CHECK(server.send(verb::put, "/api/drawings/20261204-100432/0009-r1/label",
                    label_body("20261204-100432/0009-r1", "ellipse").dump())
            .result() == status::not_found);
  CHECK(nlohmann::json::parse(server.get("/api/drawings").body())["drawings"][0]["label"] == "ellipse");
}

TEST_CASE("drawing paths that aren't a drawing's own files are 404") {
  const inkcast::test::TempDir dir;
  write_example_drawing(dir.path());
  const RunningServer server(dir.path());
  for (const std::string target :
       {"/api/drawings/../secret.json", "/api/drawings/20261204-100432/../secret.json",
        "/api/drawings/20261204-100432/..%2Fsecret.json", "/api/drawings/..%2F20261204-100432/0007-r12.json",
        "/api/drawings/20261204-100432/0007-r12.txt", "/api/drawings/20261204-100432/0007-r12",
        "/api/drawings/20261204-100432", "/api/drawings/2026-1204-100432/0007-r12.json",
        "/api/drawings/20261204-100432/0007-r12.json/x", "/api/drawingsx"}) {
    INFO(target);
    CHECK(server.get(target).result() == beast::http::status::not_found);
  }
  CHECK(server
            .send(beast::http::verb::put, "/api/drawings/../20261204-100432/0007-r12/label",
                  label_body("20261204-100432/0007-r12", "ellipse").dump())
            .result() == beast::http::status::not_found);
  CHECK_FALSE(std::filesystem::exists(dir.path() / "20261204-100432" / "0007-r12.label.json"));
}

TEST_CASE("without --collect the labelling page and its endpoints are 404") {
  const inkcast::test::TempDir dir;
  write_example_drawing(dir.path());
  const RunningServer server;
  CHECK(server.get("/label").result() == beast::http::status::not_found);
  CHECK(server.get("/api/drawings").result() == beast::http::status::not_found);
  CHECK(server.get("/api/drawings/20261204-100432/0007-r12.json").result() == beast::http::status::not_found);
  CHECK(server
            .send(beast::http::verb::put, "/api/drawings/20261204-100432/0007-r12/label",
                  label_body("20261204-100432/0007-r12", "ellipse").dump())
            .result() == beast::http::status::not_found);
}
