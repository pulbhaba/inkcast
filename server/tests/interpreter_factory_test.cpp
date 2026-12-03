#include <variant>

#include <doctest/doctest.h>

#include "interpret/claude_interpreter.hpp"
#include "interpret/interpreter_factory.hpp"

TEST_CASE("without an API key every region is shown as drawn, with a warning saying why") {
  using namespace inkcast;
  const interpret::InterpreterOptions options;
  CHECK(options.model == "claude-haiku-5-5");
  CHECK(interpret::interpreter_warning(options).has_value());
  CHECK_FALSE(interpret::interpreter_warning({.api_key = "sk-test", .model = "claude-haiku-5-5"}).has_value());

  const auto interpreter = interpret::make_interpreter(options);
  REQUIRE(interpreter != nullptr);
  const auto actions = interpreter->interpret({.marked_jpeg = {}, .regions = {{3, {0, 0, 5, 5}, 20}, {4, {9, 9, 5, 5}, 20}}, .board = {}});
  REQUIRE(actions.size() == 2);
  CHECK(std::get<protocol::UncertainInkAction>(actions[1]).region_ids.at(0).value == "4");
}

TEST_CASE("with an API key the model is Claude") {
  using namespace inkcast;
  const auto interpreter = interpret::make_interpreter({.api_key = "sk-test", .model = "claude-haiku-5-5"});
  CHECK(dynamic_cast<interpret::ClaudeInterpreter*>(interpreter.get()) != nullptr);
}
