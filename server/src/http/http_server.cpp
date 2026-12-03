#include "http/http_server.hpp"

#include <chrono>

#include <boost/asio/as_tuple.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

#include "http/router.hpp"

namespace inkcast::http {
namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
using tcp = asio::ip::tcp;

constexpr auto idle_timeout = std::chrono::seconds(30);
constexpr auto use_tuple = asio::as_tuple(asio::use_awaitable);

asio::awaitable<void> serve(beast::tcp_stream stream) {
  beast::flat_buffer buffer;
  for (;;) {
    Request request;
    stream.expires_after(idle_timeout);
    const auto [read_error, read_bytes] = co_await beast::http::async_read(stream, buffer, request, use_tuple);
    if (read_error) {
      break;
    }
    Response response = respond(request);
    const auto [write_error, written_bytes] = co_await beast::http::async_write(stream, response, use_tuple);
    if (write_error || !response.keep_alive()) {
      break;
    }
  }
  beast::error_code ignored;
  stream.socket().shutdown(tcp::socket::shutdown_send, ignored);
}

asio::awaitable<void> accept_loop(tcp::acceptor& acceptor) {
  for (;;) {
    // Accepting into our own socket, not one returned in the result tuple: GCC 15 at -O3 reports that
    // tuple's socket as maybe-uninitialized in the coroutine frame.
    tcp::socket socket(acceptor.get_executor());
    const auto [accept_error] = co_await acceptor.async_accept(socket, use_tuple);
    if (accept_error == asio::error::operation_aborted) {
      co_return;
    }
    if (!accept_error) {
      asio::co_spawn(acceptor.get_executor(), serve(beast::tcp_stream(std::move(socket))), asio::detached);
    }
  }
}

}  // namespace

HttpServer::HttpServer(asio::io_context& io, const tcp::endpoint& endpoint) : acceptor_(io, endpoint) {}

void HttpServer::start() { asio::co_spawn(acceptor_.get_executor(), accept_loop(acceptor_), asio::detached); }

std::uint16_t HttpServer::port() const { return acceptor_.local_endpoint().port(); }

}  // namespace inkcast::http
