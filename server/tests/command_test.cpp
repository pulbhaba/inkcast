#include <array>
#include <filesystem>
#include <variant>

#include <doctest/doctest.h>

#include "cli/command.hpp"

namespace {

using namespace inkcast::cli;

template <std::size_t N>
Command parse(std::array<const char*, N> args) {
  return parse_command(std::span<char* const>(const_cast<char* const*>(args.data()), N));
}

}  // namespace

TEST_CASE("the server listens on localhost:8686 unless --host and --port say otherwise") {
  const auto defaults = std::get<RunOptions>(parse(std::array{"inkcast"}));
  CHECK(defaults.host.to_string() == "127.0.0.1");
  CHECK(defaults.port == default_port);

  const auto options = std::get<RunOptions>(parse(std::array{"inkcast", "--host", "0.0.0.0", "--port", "9000"}));
  CHECK(options.host.to_string() == "0.0.0.0");
  CHECK(options.port == 9000);

  CHECK(std::holds_alternative<UsageError>(parse(std::array{"inkcast", "--host", "not-an-ip"})));
}

TEST_CASE("--provider, --model and --base-url choose the model, for the server and for replay") {
  CHECK(std::get<RunOptions>(parse(std::array{"inkcast"})).model.provider.empty());
  const auto run = std::get<RunOptions>(
      parse(std::array{"inkcast", "--provider", "ollama", "--model", "qwen2.5vl", "--base-url", "http://gpu-box:11434/v1"}));
  CHECK(run.model.provider == "ollama");
  CHECK(run.model.model == "qwen2.5vl");
  CHECK(run.model.base_url == "http://gpu-box:11434/v1");
  CHECK(std::holds_alternative<UsageError>(parse(std::array{"inkcast", "--provider"})));

  const auto replay = std::get<inkcast::replay::ReplayOptions>(parse(
      std::array{"inkcast", "replay", "--out", "marked", "--provider", "openai", "--model", "gpt-test", "a.jpg", "b.jpg"}));
  CHECK(replay.photos.size() == 2);
  CHECK(replay.out_dir == std::filesystem::path("marked"));
  CHECK(replay.model.provider == "openai");
  CHECK(replay.model.model == "gpt-test");
  CHECK(std::holds_alternative<UsageError>(parse(std::array{"inkcast", "replay"})));
  CHECK(std::holds_alternative<UsageError>(parse(std::array{"inkcast", "replay", "a.jpg", "--model"})));
}

TEST_CASE("--collect is off unless given, for the server, debug and replay") {
  CHECK_FALSE(std::get<RunOptions>(parse(std::array{"inkcast"})).collect_dir.has_value());
  const auto run = std::get<RunOptions>(parse(std::array{"inkcast", "--collect", "drawings", "--port", "9000"}));
  CHECK(run.collect_dir == std::filesystem::path("drawings"));
  CHECK(run.port == 9000);
  CHECK(std::holds_alternative<UsageError>(parse(std::array{"inkcast", "--collect"})));

  const auto debug = std::get<inkcast::debug::DebugOptions>(
      parse(std::array{"inkcast", "debug", "--collect", "drawings", "a.jpg"}));
  CHECK(debug.collect_dir == std::filesystem::path("drawings"));
  CHECK(debug.photos.size() == 1);
  CHECK_FALSE(std::get<inkcast::debug::DebugOptions>(parse(std::array{"inkcast", "debug", "a.jpg"})).collect_dir);
  CHECK(std::holds_alternative<UsageError>(parse(std::array{"inkcast", "debug", "a.jpg", "--collect"})));

  const auto replay = std::get<inkcast::replay::ReplayOptions>(
      parse(std::array{"inkcast", "replay", "--collect", "drawings", "--out", "marked", "a.jpg"}));
  CHECK(replay.collect_dir == std::filesystem::path("drawings"));
  CHECK(replay.out_dir == std::filesystem::path("marked"));
  CHECK(std::holds_alternative<UsageError>(parse(std::array{"inkcast", "replay", "a.jpg", "--collect"})));
}

TEST_CASE("--no-shape-model turns the shape model off, for the server, debug and replay") {
  CHECK_FALSE(std::get<RunOptions>(parse(std::array{"inkcast"})).model.no_shape_model);
  CHECK(std::get<RunOptions>(parse(std::array{"inkcast", "--no-shape-model"})).model.no_shape_model);
  CHECK(std::get<RunOptions>(parse(std::array{"inkcast", "--port", "9000", "--no-shape-model"})).port == 9000);
  CHECK(std::get<inkcast::replay::ReplayOptions>(parse(std::array{"inkcast", "replay", "--no-shape-model", "a.jpg"}))
            .model.no_shape_model);
  CHECK(std::get<inkcast::debug::DebugOptions>(parse(std::array{"inkcast", "debug", "--no-shape-model", "a.jpg"}))
            .no_shape_model);
  CHECK_FALSE(std::get<inkcast::debug::DebugOptions>(parse(std::array{"inkcast", "debug", "a.jpg"})).no_shape_model);
}
