#pragma once

#include <boost/asio/awaitable.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/websocket/stream.hpp>

#include "http/router.hpp"
#include "session/session_hub.hpp"

namespace inkcast::http {

using WebSocket = boost::beast::websocket::stream<boost::beast::tcp_stream>;

/**
 * The phone on `/phone`: `hello` comes first, then `heartbeat` text messages and binary frames. A
 * binary message over 1 MiB is refused and the connection closed.
 */
boost::asio::awaitable<void> serve_phone(WebSocket socket, Request upgrade, session::SessionHub& hub);

/** A browser on `/board`: browser messages out, viewer messages in. */
boost::asio::awaitable<void> serve_board(WebSocket socket, Request upgrade, session::SessionHub& hub);

}  // namespace inkcast::http
