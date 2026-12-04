#include "http/router.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

Response no_content(const Request& request) {
  Response response{beast_http::status::no_content, request.version()};
  response.set(beast_http::field::server, "inkcast/" INKCAST_VERSION);
  response.keep_alive(request.keep_alive());
  response.prepare_payload();
  return response;
}

/** `path` split at each `/`. */
std::vector<std::string_view> segments(std::string_view path) {
  std::vector<std::string_view> parts;
  for (std::size_t start = 0;;) {
    const auto slash = path.find('/', start);
    parts.push_back(path.substr(start, slash - start));
    if (slash == std::string_view::npos) {
      return parts;
    }
    start = slash + 1;
  }
}

/**
 * `/api/drawings`, `/api/drawings/<folder>/<file>` and `PUT /api/drawings/<folder>/<name>/label`;
 * `rest` is the path after `/api/drawings`.
 */
Response drawings_api(const Request& request, std::string_view rest, const collect::DrawingStore& drawings) {
  const bool get = request.method() == beast_http::verb::get;
  if (rest.empty()) {
    if (!get) {
      return error(request, beast_http::status::method_not_allowed);
    }
    nlohmann::json list = nlohmann::json::array();
    for (const auto& drawing : drawings.list()) {
      const auto label = drawing.label ? nlohmann::json(*drawing.label) : nlohmann::json(nullptr);
      list.push_back({{"id", drawing.id}, {"label", label}});
    }
    const nlohmann::json body{{"drawings", std::move(list)}};
    Response response = make_response(request, beast_http::status::ok, "application/json", body.dump());
    response.set(beast_http::field::cache_control, "no-store");
    return response;
  }
  const auto parts = rest.starts_with('/') ? segments(rest.substr(1)) : std::vector<std::string_view>{};
  if (parts.size() == 2 && get) {
    auto file = drawings.file(parts[0], parts[1]);
    if (!file) {
      return error(request, beast_http::status::not_found);
    }
    Response response = make_response(request, beast_http::status::ok, file->mime, std::move(file->bytes));
    response.set(beast_http::field::cache_control, "no-store");
    return response;
  }
  if (parts.size() == 3 && parts[2] == "label" && request.method() == beast_http::verb::put) {
    switch (drawings.save_label(parts[0], parts[1], request.body())) {
      case collect::LabelSaved::saved: return no_content(request);
      case collect::LabelSaved::invalid: return error(request, beast_http::status::bad_request);
      case collect::LabelSaved::not_found: return error(request, beast_http::status::not_found);
      case collect::LabelSaved::failed: return error(request, beast_http::status::internal_server_error);
    }
  }
  return error(request, beast_http::status::not_found);
}

}  // namespace

std::string_view request_path(const Request& request) {
  const std::string_view target = request.target();
  return target.substr(0, target.find('?'));
}

Response respond(const Request& request, const image::Bytes* frame, const collect::DrawingStore* drawings) {
  const auto requested = request_path(request);
  constexpr std::string_view drawings_prefix = "/api/drawings";
  if (requested.starts_with(drawings_prefix) &&
      (requested.size() == drawings_prefix.size() || requested[drawings_prefix.size()] == '/')) {
    return drawings != nullptr ? drawings_api(request, requested.substr(drawings_prefix.size()), *drawings)
                               : error(request, beast_http::status::not_found);
  }
  if (request.method() != beast_http::verb::get) {
    return error(request, beast_http::status::method_not_allowed);
  }
  if (requested == "/health") {
    return health(request);
  }
  if (requested == "/frame.jpg") {
    return latest_frame(request, frame);
  }
  // "/" is the viewer's index page, and so is the labelling page, which the viewer shows when collecting.
  const bool index = requested == "/" || (drawings != nullptr && requested == "/label");
  const std::string_view path = index ? "/index.html" : requested;
  const auto assets = web::assets();
  const auto asset = std::ranges::find(assets, path, &web::Asset::path);
  if (asset == assets.end()) {
    return error(request, beast_http::status::not_found);
  }
  return make_response(request, beast_http::status::ok, mime_type(path), std::string(asset->bytes.begin(), asset->bytes.end()));
}

}  // namespace inkcast::http
