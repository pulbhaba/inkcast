#include "cli/command.hpp"

#include <charconv>
#include <string>

namespace inkcast::cli {
namespace {

/** The field a model flag sets, or null when `name` isn't one. */
std::string* model_field(interpret::ModelChoice& choice, std::string_view name) {
  if (name == "--provider") {
    return &choice.provider;
  }
  if (name == "--model") {
    return &choice.model;
  }
  if (name == "--effort") {
    return &choice.effort;
  }
  return name == "--base-url" ? &choice.base_url : nullptr;
}

/** `args` are the arguments after `debug`. */
Command parse_debug(std::span<char* const> args) {
  debug::DebugOptions options;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view arg = args[i];
    if (arg == "--no-shape-model") {
      options.no_shape_model = true;
    } else if (arg == "--out" || arg == "--collect") {
      if (i + 1 == args.size()) {
        return UsageError{"--out and --collect each need a directory"};
      }
      (arg == "--out" ? options.out_dir : options.collect_dir.emplace()) = args[++i];
    } else {
      options.photos.emplace_back(arg);
    }
  }
  if (options.photos.empty()) {
    return UsageError{"debug needs at least one photo"};
  }
  return options;
}

/** `args` are the arguments after `replay`. */
Command parse_replay(std::span<char* const> args) {
  replay::ReplayOptions options;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view arg = args[i];
    if (arg == "--no-shape-model") {
      options.model.no_shape_model = true;
    } else if (auto* field = model_field(options.model, arg)) {
      if (i + 1 == args.size()) {
        return UsageError{"--provider, --model, --base-url and --effort each need a value"};
      }
      *field = args[++i];
    } else if (arg == "--out" || arg == "--collect") {
      if (i + 1 == args.size()) {
        return UsageError{"--out and --collect each need a directory"};
      }
      (arg == "--out" ? options.out_dir : options.collect_dir) = args[++i];
    } else {
      options.photos.emplace_back(arg);
    }
  }
  if (options.photos.empty()) {
    return UsageError{"replay needs at least one photo"};
  }
  return options;
}

/** Sets one `--port`, `--host`, `--collect` or model flag's value; returns the error message, or an empty one. */
std::string_view set_option(RunOptions& options, std::string_view name, std::string_view value) {
  if (auto* field = model_field(options.model, name)) {
    *field = value;
    return "";
  }
  if (name == "--collect") {
    options.collect_dir = value;
    return value.empty() ? "--collect needs a directory" : "";
  }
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
  if (args.size() > 1 && std::string_view{args[1]} == "replay") {
    return parse_replay(args.subspan(2));
  }
  RunOptions options;
  for (std::size_t i = 1; i < args.size(); ++i) {
    const std::string_view arg = args[i];
    if (arg == "--help" || arg == "-h") {
      return ShowUsage{};
    }
    if (arg == "--no-shape-model") {
      options.model.no_shape_model = true;
      continue;
    }
    const bool known =
        arg == "--port" || arg == "--host" || arg == "--collect" || model_field(options.model, arg) != nullptr;
    if (!known || i + 1 == args.size()) {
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
