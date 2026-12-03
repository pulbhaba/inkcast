#include <array>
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
