#include "interpret/interpreter_factory.hpp"

#include "interpret/null_interpreter.hpp"

namespace inkcast::interpret {

std::unique_ptr<VisionInterpreter> make_interpreter(const InterpreterOptions&) { return std::make_unique<NullInterpreter>(); }

std::optional<std::string> interpreter_warning(const InterpreterOptions& options) {
  if (!options.api_key.empty()) {
    return std::nullopt;
  }
  return "ANTHROPIC_API_KEY is not set, so ink is shown as drawn instead of as clean shapes and text.";
}

}  // namespace inkcast::interpret
