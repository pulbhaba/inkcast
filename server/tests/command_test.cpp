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
