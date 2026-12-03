#include "interpret/interpreter_factory.hpp"

#include <utility>

#include "interpret/claude_interpreter.hpp"
#include "interpret/local_interpreter.hpp"

namespace inkcast::interpret {

std::unique_ptr<VisionInterpreter> make_interpreter(const InterpreterOptions& options) {
  if (options.api_key.empty()) {
    return std::make_unique<LocalInterpreter>();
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
  return "ANTHROPIC_API_KEY is not set, so only simple shapes, lines and arrows are read; text and other ink are shown as drawn.";
}

}  // namespace inkcast::interpret
