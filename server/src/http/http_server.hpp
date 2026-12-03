#pragma once

#include <cstdint>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

namespace inkcast::http {

/** Listens on one address and answers each connection with `respond`. Runs on the io_context's threads. */
class HttpServer {
 public:
  /** Binds and listens straight away, so `port()` is known before `start()`. Port 0 picks a free port. */
  HttpServer(boost::asio::io_context& io, const boost::asio::ip::tcp::endpoint& endpoint);

  /** Starts accepting connections; they are served when the io_context runs. */
  void start();

  [[nodiscard]] std::uint16_t port() const;

 private:
  boost::asio::ip::tcp::acceptor acceptor_;
};

}  // namespace inkcast::http
