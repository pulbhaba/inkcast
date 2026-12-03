#pragma once

#include <stdexcept>
#include <vector>

#include "image/image.hpp"
#include "ink/region_diff.hpp"
#include "protocol/ai_action.hpp"
#include "protocol/board.hpp"

namespace inkcast::interpret {

/** What the model is shown about one frame's new ink. */
struct InterpretInput {
  /** The page with a numbered box around each new region, as `ink::MarkedImage` renders it (JPEG). */
  image::Bytes marked_jpeg;
  /** The new regions, numbered as in the marked image, in the page's own pixels. */
  std::vector<ink::Region> regions;
  /** The board before this frame, so the model can refer to objects already on it. */
  protocol::Board board;
};

/** No usable answer: the call failed, timed out, was refused, or didn't match the schema. */
class InterpretError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/**
 * Says what the new ink is, in terms of region numbers and existing object ids only. Blocking: the
 * session calls it off the network thread, one call per session at a time.
 */
class VisionInterpreter {
 public:
  virtual ~VisionInterpreter() = default;

  /** Throws `InterpretError` when there is no usable answer. */
  [[nodiscard]] virtual std::vector<protocol::AiAction> interpret(const InterpretInput& input) = 0;
};

}  // namespace inkcast::interpret
