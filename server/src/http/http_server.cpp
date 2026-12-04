#include "http/http_server.hpp"

#include <chrono>
#include <utility>

#include <boost/asio/as_tuple.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket/rfc6455.hpp>

#include "http/router.hpp"
#include "http/websockets.hpp"

namespace inkcast::http {
namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
using tcp = asio::ip::tcp;

constexpr auto idle_timeout = std::chrono::seconds(30);
constexpr auto use_tuple = asio::as_tuple(asio::use_awaitable);

asio::awaitable<void> serve(beast::tcp_stream stream, session::SessionHub& hub, const collect::DrawingStore* drawings) {
  beast::flat_buffer buffer;
  for (;;) {
    Request request;
    stream.expires_after(idle_timeout);
    const auto [read_error, read_bytes] = co_await beast::http::async_read(stream, buffer, request, use_tuple);
    if (read_error) {
      break;
    }
    if (beast::websocket::is_upgrade(request)) {
      const auto path = request_path(request);
      if (path == "/phone") {
        co_await serve_phone(WebSocket(std::move(stream)), std::move(request), hub);
        co_return;
      }
      if (path == "/board") {
        co_await serve_board(WebSocket(std::move(stream)), std::move(request), hub);
        co_return;
      }
    }
    const auto frame = hub.latest_frame();
    Response response = respond(request, frame.get(), drawings);
    const auto [write_error, written_bytes] = co_await beast::http::async_write(stream, response, use_tuple);
    if (write_error || !response.keep_alive()) {
      break;
    }
  }
  beast::error_code ignored;
  stream.socket().shutdown(tcp::socket::shutdown_send, ignored);
}

asio::awaitable<void> accept_loop(tcp::acceptor& acceptor, session::SessionHub& hub, const collect::DrawingStore* drawings) {
  for (;;) {
    // Accepting into our own socket, not one returned in the result tuple: GCC 15 at -O3 reports that
    // tuple's socket as maybe-uninitialized in the coroutine frame.
    tcp::socket socket(acceptor.get_executor());
    const auto [accept_error] = co_await acceptor.async_accept(socket, use_tuple);
    if (accept_error == asio::error::operation_aborted) {
      co_return;
    }
    if (!accept_error) {
      asio::co_spawn(acceptor.get_executor(), serve(beast::tcp_stream(std::move(socket)), hub, drawings), asio::detached);
    }
  }
}

}  // namespace

HttpServer::HttpServer(asio::io_context& io, const tcp::endpoint& endpoint, session::SessionHub& hub,
                       const std::optional<std::filesystem::path>& collect_dir)
    : acceptor_(io, endpoint), hub_(hub) {
  if (collect_dir) {
    drawings_.emplace(*collect_dir);
  }
}

void HttpServer::start() {
  const collect::DrawingStore* drawings = drawings_ ? &*drawings_ : nullptr;
  asio::co_spawn(acceptor_.get_executor(), accept_loop(acceptor_, hub_, drawings), asio::detached);
}

std::uint16_t HttpServer::port() const { return acceptor_.local_endpoint().port(); }

}  // namespace inkcast::http
