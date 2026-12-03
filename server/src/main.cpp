#include <csignal>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <variant>

#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>

#include "cli/command.hpp"
#include "debug/debug_command.hpp"
#include "http/http_server.hpp"
#include "interpret/interpreter_factory.hpp"
#include "replay/replay_command.hpp"
#include "session/session_hub.hpp"
#include "util/overloaded.hpp"

namespace {

using namespace inkcast::cli;
namespace interpret = inkcast::interpret;

constexpr std::string_view usage =
    "Usage: inkcast [--host <ip>] [--port <number>] [--model <id>]       run the server (default 127.0.0.1:8686)\n"
    "       inkcast debug [--out <dir>] <photo.jpg>...                   run photos through the ink pipeline\n"
    "       inkcast replay [--out <dir>] [--model <id>] <photo.jpg>...   run photos through the whole pipeline\n"
    "                                                                    and print the board\n"
    "The model (default claude-haiku-5-5) is asked when ANTHROPIC_API_KEY is set. Without it, simple\n"
    "shapes, lines and arrows are recognised locally, and text and other ink are shown as drawn.\n";

/** An environment variable's value, or empty. MSVC deprecates getenv, so Windows uses _dupenv_s. */
std::string environment(const char* name) {
#ifdef _MSC_VER
  char* value = nullptr;
  std::size_t size = 0;
  if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
    return {};
  }
  std::string result(value);
  std::free(value);
  return result;
#else
  const char* value = std::getenv(name);
  return value != nullptr ? value : "";
#endif
}

interpret::InterpreterOptions interpreter_options(const std::string& model) {
  return {.api_key = environment("ANTHROPIC_API_KEY"), .model = model};
}

int run(const RunOptions& options) {
  const auto interpreter = interpreter_options(options.model);
  boost::asio::io_context io;
  inkcast::session::SessionHub hub(io.get_executor(), interpret::make_interpreter(interpreter),
                                   interpret::interpreter_warning(interpreter));
  inkcast::http::HttpServer server(io, {options.host, options.port}, hub);
  server.start();
  boost::asio::signal_set signals(io, SIGINT, SIGTERM);
  signals.async_wait([&io](const boost::system::error_code&, int) { io.stop(); });
  const bool local = options.host.is_loopback() || options.host.is_unspecified();
  std::cout << "Inkcast " INKCAST_VERSION " is running at http://" << (local ? "localhost" : options.host.to_string()) << ":"
            << server.port() << "/" << std::endl;
  if (const auto warning = interpret::interpreter_warning(interpreter)) {
    std::cout << *warning << std::endl;
  }
  io.run();
  return 0;
}

int replay(const inkcast::replay::ReplayOptions& options) {
  const auto interpreter_settings = interpreter_options(options.model);
  if (const auto warning = interpret::interpreter_warning(interpreter_settings)) {
    std::cerr << *warning << "\n";
  }
  const auto interpreter = interpret::make_interpreter(interpreter_settings);
  return inkcast::replay::run_replay(options, *interpreter);
}

}  // namespace

int main(int argc, char* argv[]) {
  const auto command = parse_command(std::span<char* const>(argv, static_cast<std::size_t>(argc)));
  try {
    return std::visit(inkcast::Overloaded{
                          [](const RunOptions& options) { return run(options); },
                          [](const inkcast::debug::DebugOptions& options) { return inkcast::debug::run_debug(options); },
                          [](const inkcast::replay::ReplayOptions& options) { return replay(options); },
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
