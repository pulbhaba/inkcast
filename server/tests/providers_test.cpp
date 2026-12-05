#include <map>
#include <string>
#include <utility>
#include <variant>

#include <doctest/doctest.h>

#include "interpret/local_interpreter.hpp"
#include "interpret/model_interpreter.hpp"
#include "interpret/providers.hpp"

namespace {

namespace interpret = inkcast::interpret;
namespace protocol = inkcast::protocol;

/** An environment holding only `variables`. */
interpret::Environment environment_of(std::map<std::string, std::string, std::less<>> variables) {
  return [variables = std::move(variables)](std::string_view name) {
    const auto found = variables.find(name);
    return found == variables.end() ? std::string() : found->second;
  };
}

std::string error_of(const interpret::ModelChoice& choice, const interpret::Environment& environment) {
  try {
    (void)interpret::make_interpreter(choice, environment);
  } catch (const interpret::ModelChoiceError& error) {
    return error.what();
  }
  return {};
}

/** A choice; empty strings are flags not given. */
interpret::ModelChoice choice(std::string provider, std::string model = {}, std::string base_url = {},
                              std::string effort = {}) {
  return {.provider = std::move(provider), .model = std::move(model), .base_url = std::move(base_url),
          .effort = std::move(effort)};
}

bool is_model(const interpret::ModelSetup& setup) {
  return dynamic_cast<interpret::ModelInterpreter*>(setup.interpreter.get()) != nullptr;
}

}  // namespace

TEST_CASE("the local reader uses the shape model unless --no-shape-model or INKCAST_SHAPE_MODEL=off says otherwise") {
  const auto uses_model = [](const interpret::ModelChoice& chosen, const interpret::Environment& environment) {
    const auto setup = interpret::make_interpreter(chosen, environment);
    const auto* local = dynamic_cast<interpret::LocalInterpreter*>(setup.interpreter.get());
    REQUIRE(local != nullptr);
    return local->use_shape_model;
  };
  CHECK(uses_model({}, environment_of({})));
  CHECK(uses_model(choice("local"), environment_of({})));
  interpret::ModelChoice off;
  off.no_shape_model = true;
  CHECK_FALSE(uses_model(off, environment_of({})));
  CHECK_FALSE(uses_model({}, environment_of({{"INKCAST_SHAPE_MODEL", "off"}})));
  CHECK_FALSE(uses_model({}, environment_of({{"INKCAST_SHAPE_MODEL", "0"}})));
  CHECK(uses_model({}, environment_of({{"INKCAST_SHAPE_MODEL", "on"}})));
}

TEST_CASE("with no provider and no Anthropic key, shapes are read locally, with a warning saying why the rest shows as drawn") {
  const auto setup = interpret::make_interpreter({}, environment_of({{"OPENAI_API_KEY", "sk-openai"}}));
  CHECK(dynamic_cast<interpret::LocalInterpreter*>(setup.interpreter.get()) != nullptr);
  REQUIRE(setup.warning.has_value());
  CHECK(setup.warning->find("--help") != std::string::npos);

  // With no ink mask to read, every region is shown as drawn.
  const auto actions = setup.interpreter->interpret(
      {.marked_jpeg = {}, .regions = {{3, {0, 0, 5, 5}, 20, {}, {}}, {4, {9, 9, 5, 5}, 20, {}, {}}}, .new_ink = {}, .board = {}});
  REQUIRE(actions.size() == 2);
  CHECK(std::get<protocol::UncertainInkAction>(actions[1]).region_ids.at(0).value == "4");

  CHECK(dynamic_cast<interpret::LocalInterpreter*>(
            interpret::make_interpreter(choice("local"), environment_of({{"ANTHROPIC_API_KEY", "sk-ant"}}))
                .interpreter.get()) != nullptr);
}

TEST_CASE("with an Anthropic key and no provider, Claude Haiku is asked") {
  const auto setup = interpret::make_interpreter({}, environment_of({{"ANTHROPIC_API_KEY", "sk-ant"}}));
  CHECK(is_model(setup));
  CHECK_FALSE(setup.warning.has_value());
  CHECK(setup.description.find("claude-haiku-5-5 (anthropic) at https://api.anthropic.com") != std::string::npos);
}

TEST_CASE("each named provider takes its own key variable, and every one but anthropic needs a model") {
  const auto environment = environment_of({{"OPENAI_API_KEY", "sk-openai"}, {"GEMINI_API_KEY", "g-key"}});
  const auto openai = interpret::make_interpreter(choice("openai", "gpt-test"), environment);
  CHECK(is_model(openai));
  CHECK(openai.description.find("gpt-test (openai) at https://api.openai.com/v1") != std::string::npos);
  CHECK(is_model(interpret::make_interpreter(choice("gemini", "gemini-test"), environment)));

  CHECK(error_of(choice("openai"), environment).find("--model") != std::string::npos);
  CHECK(error_of(choice("openrouter", "m"), environment).find("OPENROUTER_API_KEY") != std::string::npos);
  CHECK(error_of(choice("anthropic"), environment).find("ANTHROPIC_API_KEY") != std::string::npos);
  CHECK(error_of(choice("mystery"), environment).find("ollama") != std::string::npos);
}

TEST_CASE("ollama needs no key, and any OpenAI-compatible server can be named by its URL") {
  const auto none = environment_of({});
  const auto ollama = interpret::make_interpreter(choice("ollama", "qwen2.5vl"), none);
  CHECK(ollama.description.find("http://localhost:11434/v1") != std::string::npos);
  const auto remote =
      interpret::make_interpreter(choice("ollama", "qwen2.5vl", "http://gpu-box:11434/v1"), none);
  CHECK(remote.description.find("http://gpu-box:11434/v1") != std::string::npos);

  CHECK(error_of(choice("openai-compatible", "m"), none).find("--base-url") != std::string::npos);
  CHECK(is_model(interpret::make_interpreter(
      choice("openai-compatible", "m", "http://localhost:1234/v1"), none)));
  CHECK(error_of(choice("ollama", "m", "localhost:11434"), none).find("not an http") !=
        std::string::npos);
}

TEST_CASE("flags win over INKCAST_* variables, and INKCAST_API_KEY over the provider's own key") {
  const auto environment = environment_of({{"INKCAST_PROVIDER", "openai"},
                                           {"INKCAST_MODEL", "gpt-env"},
                                           {"INKCAST_API_KEY", "sk-inkcast"}});
  CHECK(interpret::make_interpreter({}, environment).description.find("gpt-env (openai)") != std::string::npos);
  CHECK(interpret::make_interpreter(choice("", "gpt-flag"), environment).description.find("gpt-flag (openai)") !=
        std::string::npos);
  CHECK(interpret::make_interpreter(choice("gemini", "g"), environment).description.find("(gemini)") !=
        std::string::npos);
}

TEST_CASE("models are asked for low effort unless --effort or INKCAST_EFFORT says otherwise") {
  const auto environment = environment_of({{"OPENAI_API_KEY", "sk-openai"}});
  CHECK(interpret::make_interpreter(choice("openai", "gpt-test"), environment).description.find("effort low") !=
        std::string::npos);
  CHECK(interpret::make_interpreter(choice("openai", "gpt-test", "", "none"), environment).description.find("effort none") !=
        std::string::npos);
  const auto from_variable = environment_of({{"OPENAI_API_KEY", "sk-openai"}, {"INKCAST_EFFORT", "medium"}});
  CHECK(interpret::make_interpreter(choice("openai", "gpt-test"), from_variable).description.find("effort medium") !=
        std::string::npos);
}
