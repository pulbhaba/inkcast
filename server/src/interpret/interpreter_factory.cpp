#include "interpret/interpreter_factory.hpp"

#include <utility>

#include "interpret/claude_interpreter.hpp"
#include "interpret/null_interpreter.hpp"

namespace inkcast::interpret {

std::unique_ptr<VisionInterpreter> make_interpreter(const InterpreterOptions& options) {
  if (options.api_key.empty()) {
    return std::make_unique<NullInterpreter>();
  }
  ClaudeOptions claude;
  claude.api_key = options.api_key;
  claude.model = options.model;
  return std::make_unique<ClaudeInterpreter>(std::move(claude));
}

std::optional<std::string> interpreter_warning(const InterpreterOptions& options) {
  if (!options.api_key.empty()) {
    return std::nullopt;
  }
  return "ANTHROPIC_API_KEY is not set, so ink is shown as drawn instead of as clean shapes and text.";
}

}  // namespace inkcast::interpret
