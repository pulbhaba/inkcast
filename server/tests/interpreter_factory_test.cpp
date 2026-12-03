#include <variant>

#include <doctest/doctest.h>

#include "interpret/claude_interpreter.hpp"
#include "interpret/interpreter_factory.hpp"
#include "interpret/local_interpreter.hpp"

TEST_CASE("without an API key shapes are read locally, with a warning saying why the rest shows as drawn") {
  using namespace inkcast;
  const interpret::InterpreterOptions options;
  CHECK(options.model == "claude-haiku-5-5");
  CHECK(interpret::interpreter_warning(options).has_value());
  CHECK_FALSE(interpret::interpreter_warning({.api_key = "sk-test", .model = "claude-haiku-5-5"}).has_value());

  const auto interpreter = interpret::make_interpreter(options);
  CHECK(dynamic_cast<interpret::LocalInterpreter*>(interpreter.get()) != nullptr);
  // With no ink mask to read, every region is shown as drawn.
  const auto actions = interpreter->interpret(
      {.marked_jpeg = {}, .regions = {{3, {0, 0, 5, 5}, 20}, {4, {9, 9, 5, 5}, 20}}, .new_ink = {}, .board = {}});
  REQUIRE(actions.size() == 2);
  CHECK(std::get<protocol::UncertainInkAction>(actions[1]).region_ids.at(0).value == "4");
}

TEST_CASE("with an API key the model is Claude") {
  using namespace inkcast;
  const auto interpreter = interpret::make_interpreter({.api_key = "sk-test", .model = "claude-haiku-5-5"});
  CHECK(dynamic_cast<interpret::ClaudeInterpreter*>(interpreter.get()) != nullptr);
}
