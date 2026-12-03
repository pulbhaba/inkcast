#pragma once

#include <memory>
#include <optional>
#include <string>

#include "interpret/vision_interpreter.hpp"

namespace inkcast::interpret {

inline constexpr const char* default_model = "claude-haiku-5-5";

struct InterpreterOptions {
  /** From `ANTHROPIC_API_KEY`; empty when it isn't set. */
  std::string api_key;
  /** The Claude model to ask, from `--model`. */
  std::string model = default_model;
};

/** The interpreter the options call for. For now that is always the NullInterpreter. */
std::unique_ptr<VisionInterpreter> make_interpreter(const InterpreterOptions& options);

/** The warning browsers get when there is no model to ask, so they know why ink shows as drawn. */
std::optional<std::string> interpreter_warning(const InterpreterOptions& options);

}  // namespace inkcast::interpret
