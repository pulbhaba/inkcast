#include "cli/command.hpp"

#include <charconv>
#include <string>

namespace inkcast::cli {
namespace {

/** `args` are the arguments after `debug`. */
Command parse_debug(std::span<char* const> args) {
  debug::DebugOptions options;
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

/** Sets one `--port` or `--host` value; returns the error message, or an empty one. */
std::string_view set_option(RunOptions& options, std::string_view name, std::string_view value) {
  if (name == "--port") {
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), options.port);
    return error != std::errc{} || end != value.data() + value.size() ? "--port needs a number from 0 to 65535" : "";
  }
  boost::system::error_code error;
  options.host = boost::asio::ip::make_address(std::string(value), error);
  return error ? "--host needs an IP address, such as 0.0.0.0" : "";
}

}  // namespace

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
    if ((arg != "--port" && arg != "--host") || i + 1 == args.size()) {
      return UsageError{"unknown or incomplete option"};
    }
    const std::string_view message = set_option(options, arg, args[++i]);
    if (!message.empty()) {
      return UsageError{message};
    }
  }
  return options;
}

}  // namespace inkcast::cli
