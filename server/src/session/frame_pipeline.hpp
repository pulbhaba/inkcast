#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "board/action_planner.hpp"
#include "image/image.hpp"
#include "ink/ink_extractor.hpp"
#include "ink/marked_image.hpp"
#include "ink/region_diff.hpp"
#include "interpret/vision_interpreter.hpp"
#include "protocol/board.hpp"

namespace inkcast::session {

/** What a session remembers of the page between frames. */
struct PageMemory {
  /** The last accepted page's ink; empty before the first frame and after a clear, so all ink is new. */
  std::optional<ink::InkMask> accepted;
  /** Every region numbered so far, so new regions are numbered after them. */
  std::vector<ink::Region> known;
};

/** The frame wasn't a JPEG the server can read. */
struct Unreadable {
  std::string message;
};

/** No new ink worth asking about, or the page itself changed (a hand, the lighting). */
struct Skipped {
  ink::RegionChange change;
};

/** The model gave no usable answer; the frame isn't accepted, so the next one asks again. */
struct InterpretFailed {
  std::string message;
};

/** New regions, and the board changes planned for them (possibly none). */
struct Planned {
  std::vector<ink::Region> regions;
  image::Bytes marked_jpeg;
  board::Plan plan;
  /** The decoded page, for collecting the regions' drawings. */
  image::RgbImage page;
};

using FrameOutcome = std::variant<Unreadable, Skipped, InterpretFailed, Planned>;

struct FrameResult {
  FrameOutcome outcome;
  /** What the session should remember from now on; empty when the frame leaves the memory as it was. */
  std::optional<PageMemory> memory;
  double image_processing_ms = 0;
  std::optional<double> interpreting_ms;
};

/**
 * One frame's way from JPEG to board changes: decode, find the ink, compare it with the last
 * accepted page, mark the new regions, ask the interpreter and plan its answer. The live session
 * and `inkcast replay` both run frames through it, so they behave the same.
 */
struct FramePipeline {
  ink::InkExtractor extractor;
  ink::RegionDiff diff;
  ink::MarkedImage marker;
  board::ActionPlanner planner;

  /**
   * Blocking; the board is the one the frame's ops will apply to. `on_interpreting` is called with
   * the image processing time just before the interpreter is asked, if it is.
   */
  [[nodiscard]] FrameResult run(std::span<const std::uint8_t> jpeg, const PageMemory& memory, const protocol::Board& board,
                                interpret::VisionInterpreter& interpreter,
                                const std::function<void(double image_processing_ms)>& on_interpreting) const;
};

}  // namespace inkcast::session
