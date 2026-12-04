#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

#include <boost/asio/ip/address.hpp>

#include "debug/debug_command.hpp"
#include "interpret/providers.hpp"
#include "replay/replay_command.hpp"

namespace inkcast::cli {

constexpr std::uint16_t default_port = 8686;

struct RunOptions {
  /** Loopback by default, so only this machine can reach the server. */
  boost::asio::ip::address host = boost::asio::ip::make_address("127.0.0.1");
  std::uint16_t port = default_port;
  /** `--provider`, `--model`, `--base-url` and `--effort`. */
  interpret::ModelChoice model;
  /** `--collect`: where to save each new region's drawing for labelling; off by default. */
  std::optional<std::filesystem::path> collect_dir;
};
struct ShowUsage {};
struct UsageError {
  std::string_view message;
};
using Command = std::variant<RunOptions, debug::DebugOptions, replay::ReplayOptions, ShowUsage, UsageError>;

/** `args` is the whole `argv`, program name first. */
Command parse_command(std::span<char* const> args);

}  // namespace inkcast::cli
