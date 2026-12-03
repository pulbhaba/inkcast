#pragma once

#include <stdexcept>
#include <vector>

#include "image/image.hpp"
#include "ink/region_diff.hpp"
#include "protocol/ai_action.hpp"
#include "protocol/board.hpp"

namespace inkcast::interpret {

/** What an interpreter is shown about one frame's new ink. */
struct InterpretInput {
  /** The page with a numbered box around each new region, as `ink::MarkedImage` renders it (JPEG). */
  image::Bytes marked_jpeg;
  /** The new regions, numbered as in the marked image, in the page's own pixels. */
  std::vector<ink::Region> regions;
  /**
   * The page's new ink, as `ink::NewRegions` has it: a region's box cut from it holds only that
   * region's new ink. Empty when the caller has no mask; an interpreter that reads the ink itself
   * then shows every region as drawn.
   */
  image::Mask new_ink;
  /** The board before this frame, so the interpreter can refer to objects already on it. */
  protocol::Board board;
};

/** No usable answer: the call failed, timed out, was refused, or didn't match the schema. */
class InterpretError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/**
 * Says what the new ink is, in terms of region numbers and existing object ids only. A model reads
 * the marked image; a local recogniser reads the new ink mask instead. Blocking: the session calls
 * it off the network thread, one call per session at a time.
 */
class VisionInterpreter {
 public:
  virtual ~VisionInterpreter() = default;

  /** Throws `InterpretError` when there is no usable answer. */
  [[nodiscard]] virtual std::vector<protocol::AiAction> interpret(const InterpretInput& input) = 0;
};

}  // namespace inkcast::interpret
