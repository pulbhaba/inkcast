#include <charconv>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <span>
#include <string_view>
#include <variant>

#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>

#include "debug/debug_command.hpp"
#include "http/http_server.hpp"
#include "util/overloaded.hpp"

namespace {

constexpr std::uint16_t default_port = 8686;
constexpr std::string_view usage =
    "Usage: inkcast [--port <number>]                    run the server\n"
    "       inkcast debug [--out <dir>] <photo.jpg>...   run photos through the ink pipeline\n";

struct RunOptions {
  std::uint16_t port = default_port;
};
struct ShowUsage {};
struct UsageError {
  std::string_view message;
};
using inkcast::debug::DebugOptions;
using Command = std::variant<RunOptions, DebugOptions, ShowUsage, UsageError>;

/** `args` are the arguments after `debug`. */
Command parse_debug(std::span<char* const> args) {
  DebugOptions options;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view arg = args[i];
    if (arg == "--out") {
      if (i + 1 == args.size()) {
        return UsageError{"--out needs a directory"};
      }
      options.out_dir = args[++i];
    } else {
      options.photos.emplace_back(arg);
    }
  }
  if (options.photos.empty()) {
    return UsageError{"debug needs at least one photo"};
  }
  return options;
}

Command parse_command(std::span<char* const> args) {
  if (args.size() > 1 && std::string_view{args[1]} == "debug") {
    return parse_debug(args.subspan(2));
  }
  RunOptions options;
  for (std::size_t i = 1; i < args.size(); ++i) {
    const std::string_view arg = args[i];
    if (arg == "--help" || arg == "-h") {
      return ShowUsage{};
    }
    if (arg != "--port" || i + 1 == args.size()) {
      return UsageError{"unknown or incomplete option"};
    }
    const std::string_view value = args[++i];
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), options.port);
    if (error != std::errc{} || end != value.data() + value.size()) {
      return UsageError{"--port needs a number from 0 to 65535"};
    }
  }
  return options;
}

int run(const RunOptions& options) {
  boost::asio::io_context io;
  const auto localhost = boost::asio::ip::make_address("127.0.0.1");
  inkcast::http::HttpServer server(io, {localhost, options.port});
  server.start();
  boost::asio::signal_set signals(io, SIGINT, SIGTERM);
  signals.async_wait([&io](const boost::system::error_code&, int) { io.stop(); });
  std::cout << "Inkcast " INKCAST_VERSION " is running at http://localhost:" << server.port() << "/" << std::endl;
  io.run();
  return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
  const auto command = parse_command(std::span<char* const>(argv, static_cast<std::size_t>(argc)));
  try {
    return std::visit(inkcast::Overloaded{
                          [](const RunOptions& options) { return run(options); },
                          [](const DebugOptions& options) { return inkcast::debug::run_debug(options); },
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
