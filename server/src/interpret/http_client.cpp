#include "interpret/http_client.hpp"

#include <charconv>

#include <boost/asio/awaitable.hpp>
#include <boost/asio/cancel_after.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/this_coro.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/asio/use_future.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

#include "interpret/root_certificates.hpp"

namespace inkcast::interpret {
namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace ssl = asio::ssl;
using tcp = asio::ip::tcp;

http::request<http::string_body> make_request(const Url& base, std::string_view path, const Headers& headers,
                                              std::string body) {
  http::request<http::string_body> request{http::verb::post, base.path + std::string(path), 11};
  const bool default_port = base.port == (base.secure ? 443 : 80);
  const bool ipv6 = base.host.find(':') != std::string::npos;
  const std::string host = ipv6 ? "[" + base.host + "]" : base.host;
  request.set(http::field::host, default_port ? host : host + ":" + std::to_string(base.port));
  request.set(http::field::user_agent, "inkcast/" INKCAST_VERSION);
  request.set(http::field::content_type, "application/json");
  for (const auto& [name, value] : headers) {
    request.set(name, value);
  }
  request.body() = std::move(body);
  request.prepare_payload();
  return request;
}

HttpResult result_of(http::response<http::string_body>& response) {
  return HttpResult{.status = static_cast<int>(response.result_int()),
                    .retry_after = std::string(response["retry-after"]),
                    .body = std::move(response.body())};
}

asio::awaitable<HttpResult> post_tls(ssl::context& tls, Url base, http::request<http::string_body> request,
                                     std::chrono::seconds timeout) {
  const auto executor = co_await asio::this_coro::executor;
  tcp::resolver resolver(executor);
  const auto endpoints = co_await resolver.async_resolve(base.host, std::to_string(base.port),
                                                         asio::cancel_after(timeout, asio::use_awaitable));

  beast::ssl_stream<beast::tcp_stream> stream(executor, tls);
  if (SSL_set_tlsext_host_name(stream.native_handle(), base.host.c_str()) != 1) {
    throw beast::system_error(static_cast<int>(::ERR_get_error()), asio::error::get_ssl_category());
  }
  stream.set_verify_mode(ssl::verify_peer);
  stream.set_verify_callback(ssl::host_name_verification(base.host));

  // One deadline for everything after the lookup.
  beast::get_lowest_layer(stream).expires_after(timeout);
  co_await beast::get_lowest_layer(stream).async_connect(endpoints, asio::use_awaitable);
  co_await stream.async_handshake(ssl::stream_base::client, asio::use_awaitable);
  co_await http::async_write(stream, request, asio::use_awaitable);

  beast::flat_buffer buffer;
  http::response<http::string_body> response;
  co_await http::async_read(stream, buffer, response, asio::use_awaitable);

  // No TLS close_notify: the answer is complete, and waiting for the server's would only add latency.
  beast::error_code ignored;
  beast::get_lowest_layer(stream).socket().close(ignored);
  co_return result_of(response);
}

asio::awaitable<HttpResult> post_plain(Url base, http::request<http::string_body> request, std::chrono::seconds timeout) {
  const auto executor = co_await asio::this_coro::executor;
  tcp::resolver resolver(executor);
  const auto endpoints = co_await resolver.async_resolve(base.host, std::to_string(base.port),
                                                         asio::cancel_after(timeout, asio::use_awaitable));
  beast::tcp_stream stream(executor);
  stream.expires_after(timeout);
  co_await stream.async_connect(endpoints, asio::use_awaitable);
  co_await http::async_write(stream, request, asio::use_awaitable);

  beast::flat_buffer buffer;
  http::response<http::string_body> response;
  co_await http::async_read(stream, buffer, response, asio::use_awaitable);
  beast::error_code ignored;
  stream.socket().shutdown(tcp::socket::shutdown_both, ignored);
  co_return result_of(response);
}

}  // namespace

std::optional<Url> parse_url(std::string_view text) {
  Url url;
  if (text.starts_with("https://")) {
    text.remove_prefix(8);
  } else if (text.starts_with("http://")) {
    url.secure = false;
    url.port = 80;
    text.remove_prefix(7);
  } else {
    return std::nullopt;
  }
  const auto slash = text.find('/');
  std::string_view authority = text.substr(0, slash);
  std::string_view path = slash == std::string_view::npos ? std::string_view{} : text.substr(slash);
  while (path.ends_with('/')) {
    path.remove_suffix(1);
  }
  if (path.find_first_of("?#") != std::string_view::npos) {
    return std::nullopt;
  }

  std::string_view port;
  if (authority.starts_with('[')) {
    const auto close = authority.find(']');
    if (close == std::string_view::npos) {
      return std::nullopt;
    }
    url.host = authority.substr(1, close - 1);
    const auto rest = authority.substr(close + 1);
    if (!rest.empty() && !rest.starts_with(':')) {
      return std::nullopt;
    }
    port = rest.empty() ? rest : rest.substr(1);
    if (rest == ":") {
      return std::nullopt;
    }
  } else {
    const auto colon = authority.find(':');
    url.host = authority.substr(0, colon);
    if (colon != std::string_view::npos) {
      port = authority.substr(colon + 1);
      if (port.empty()) {
        return std::nullopt;
      }
    }
  }
  if (url.host.empty() || url.host.find_first_of("@ ") != std::string::npos) {
    return std::nullopt;
  }
  if (!port.empty()) {
    const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), url.port);
    if (error != std::errc{} || end != port.data() + port.size() || url.port == 0) {
      return std::nullopt;
    }
  }
  url.path = path;
  return url;
}

struct HttpClient::Tls {
  ssl::context context{ssl::context::tls_client};
};

HttpClient::HttpClient() : tls_(std::make_unique<Tls>()) {
  tls_->context.set_verify_mode(ssl::verify_peer);
  load_root_certificates(tls_->context);
}

HttpClient::~HttpClient() = default;

HttpResult HttpClient::post(const Url& base, std::string_view path, const Headers& headers, std::string body,
                            std::chrono::seconds timeout) {
  auto request = make_request(base, path, headers, std::move(body));
  asio::io_context io;
  auto result = base.secure ? asio::co_spawn(io, post_tls(tls_->context, base, std::move(request), timeout), asio::use_future)
                            : asio::co_spawn(io, post_plain(base, std::move(request), timeout), asio::use_future);
  io.run();
  return result.get();
}

}  // namespace inkcast::interpret
