#pragma once

#include <vector>

#include "interpret/vision_interpreter.hpp"
#include "sketch/sketch.hpp"

namespace inkcast::interpret {

/**
 * Calls no model: each region's own new ink goes through the sketch recogniser. A rectangle,
 * ellipse, diamond, triangle, pentagon, hexagon or star becomes a shape. A line, arrow, curve or
 * elbow becomes a connection, straight, curved or elbow, joined at each end to a board object or a
 * shape of this frame that the end touches or nearly does; a single head marks the `to` end.
 * Anything else, and any connection the planner couldn't lay down as drawn, becomes
 * `uncertainInk`, so the board shows it as drawn rather than as a guess.
 */
class LocalInterpreter : public VisionInterpreter {
 public:
  [[nodiscard]] std::vector<protocol::AiAction> interpret(const InterpretInput& input) override;

  /** How far a line's end may stop short of the box it joins, in page pixels: about 5 mm on a 1600 px A4 page. */
  double join_distance = 32;
  /**
   * The steepest a connection with a free end may run across its box's longer side (tan 20°). The
   * planner lays a free end on the middle of that side, so a steeper stroke would come out turned.
   */
  double max_free_slope = 0.36;

 private:
  sketch::Recogniser recogniser_;
};

}  // namespace inkcast::interpret
