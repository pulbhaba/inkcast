#include "http/router.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "web_assets.hpp"

namespace inkcast::http {
namespace {

namespace beast_http = boost::beast::http;

struct ContentType {
  std::string_view extension;
  std::string_view mime;
};

constexpr std::array content_types{
    ContentType{".html", "text/html; charset=utf-8"},
    ContentType{".js", "text/javascript; charset=utf-8"},
    ContentType{".css", "text/css; charset=utf-8"},
    ContentType{".json", "application/json"},
    ContentType{".svg", "image/svg+xml"},
    ContentType{".png", "image/png"},
    ContentType{".ico", "image/x-icon"},
    ContentType{".woff2", "font/woff2"},
    ContentType{".txt", "text/plain; charset=utf-8"},
};

std::string_view mime_type(std::string_view path) {
  const auto match = std::ranges::find_if(content_types, [path](const ContentType& type) { return path.ends_with(type.extension); });
  return match == content_types.end() ? "application/octet-stream" : match->mime;
}

Response make_response(const Request& request, beast_http::status status, std::string_view mime, std::string body) {
  Response response{status, request.version()};
  response.set(beast_http::field::server, "inkcast/" INKCAST_VERSION);
  response.set(beast_http::field::content_type, mime);
  response.keep_alive(request.keep_alive());
  response.body() = std::move(body);
  response.prepare_payload();
  return response;
}

Response health(const Request& request) {
  const nlohmann::json body{{"status", "ok"}, {"version", INKCAST_VERSION}};
  return make_response(request, beast_http::status::ok, "application/json", body.dump());
}

Response error(const Request& request, beast_http::status status) {
  const nlohmann::json body{{"error", std::string(beast_http::obsolete_reason(status))}};
  return make_response(request, status, "application/json", body.dump());
}

/** The last accepted page; the browser asks again for each new one, so it isn't cached. */
Response latest_frame(const Request& request, const image::Bytes* frame) {
  if (frame == nullptr) {
    return error(request, beast_http::status::not_found);
  }
  Response response = make_response(request, beast_http::status::ok, "image/jpeg", std::string(frame->begin(), frame->end()));
  response.set(beast_http::field::cache_control, "no-store");
  return response;
}

}  // namespace

std::string_view request_path(const Request& request) {
  const std::string_view target = request.target();
  return target.substr(0, target.find('?'));
}

Response respond(const Request& request, const image::Bytes* frame) {
  if (request.method() != beast_http::verb::get) {
    return error(request, beast_http::status::method_not_allowed);
  }
  const auto requested = request_path(request);
  if (requested == "/health") {
    return health(request);
  }
  if (requested == "/frame.jpg") {
    return latest_frame(request, frame);
  }
  // "/" is the viewer's index page.
  const std::string_view path = requested == "/" ? "/index.html" : requested;
  const auto assets = web::assets();
  const auto asset = std::ranges::find(assets, path, &web::Asset::path);
  if (asset == assets.end()) {
    return error(request, beast_http::status::not_found);
  }
  return make_response(request, beast_http::status::ok, mime_type(path), std::string(asset->bytes.begin(), asset->bytes.end()));
}

}  // namespace inkcast::http
