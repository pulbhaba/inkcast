#include <csignal>
#include <iostream>
#include <span>
#include <string_view>
#include <variant>

#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>

#include "cli/command.hpp"
#include "debug/debug_command.hpp"
#include "http/http_server.hpp"
#include "util/overloaded.hpp"

namespace {

using namespace inkcast::cli;

constexpr std::string_view usage =
    "Usage: inkcast [--host <ip>] [--port <number>]      run the server (default 127.0.0.1:8686)\n"
    "       inkcast debug [--out <dir>] <photo.jpg>...   run photos through the ink pipeline\n";

int run(const RunOptions& options) {
  boost::asio::io_context io;
  inkcast::http::HttpServer server(io, {options.host, options.port});
  server.start();
  boost::asio::signal_set signals(io, SIGINT, SIGTERM);
  signals.async_wait([&io](const boost::system::error_code&, int) { io.stop(); });
  const bool local = options.host.is_loopback() || options.host.is_unspecified();
  std::cout << "Inkcast " INKCAST_VERSION " is running at http://" << (local ? "localhost" : options.host.to_string()) << ":"
            << server.port() << "/" << std::endl;
  io.run();
  return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
  const auto command = parse_command(std::span<char* const>(argv, static_cast<std::size_t>(argc)));
  try {
    return std::visit(inkcast::Overloaded{
                          [](const RunOptions& options) { return run(options); },
                          [](const inkcast::debug::DebugOptions& options) { return inkcast::debug::run_debug(options); },
                          [](ShowUsage) {
                            std::cout << usage;
                            return 0;
                          },
                          [](const UsageError& error) {
                            std::cerr << "inkcast: " << error.message << "\n" << usage;
                            return 2;
                          },
                      },
                      command);
  } catch (const std::exception& failure) {
    std::cerr << "inkcast: " << failure.what() << "\n";
    return 1;
  }
}
