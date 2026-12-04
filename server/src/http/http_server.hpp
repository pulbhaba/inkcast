#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

#include "collect/drawing_store.hpp"
#include "session/session_hub.hpp"

namespace inkcast::http {

/**
 * Listens on one address and answers each connection with `respond`, or hands it to the session as
 * a WebSocket on `/phone` or `/board`. Runs on the io_context's thread, the hub's too.
 */
class HttpServer {
 public:
  /**
   * Binds and listens straight away, so `port()` is known before `start()`. Port 0 picks a free port.
   * With `collect_dir`, the labelling page and its endpoints serve the drawings collected there.
   */
  HttpServer(boost::asio::io_context& io, const boost::asio::ip::tcp::endpoint& endpoint, session::SessionHub& hub,
             const std::optional<std::filesystem::path>& collect_dir = std::nullopt);

  /** Starts accepting connections; they are served when the io_context runs. */
  void start();

  [[nodiscard]] std::uint16_t port() const;

 private:
  boost::asio::ip::tcp::acceptor acceptor_;
  session::SessionHub& hub_;
  std::optional<collect::DrawingStore> drawings_;
};

}  // namespace inkcast::http
