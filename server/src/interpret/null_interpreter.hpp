#pragma once

#include <vector>

#include "interpret/vision_interpreter.hpp"

namespace inkcast::interpret {

/**
 * Calls no model: every region becomes `uncertainInk`, so the board shows the ink as drawn. Lets
 * the live pipeline run without an API key.
 */
class NullInterpreter : public VisionInterpreter {
 public:
  [[nodiscard]] std::vector<protocol::AiAction> interpret(const InterpretInput& input) override;
};

}  // namespace inkcast::interpret
