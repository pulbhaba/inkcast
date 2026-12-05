#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "interpret/shape_model.hpp"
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
 *
 * With the shape model on (the default), each region's ink also goes through the shape CNN, and
 * `sketch` keeps supplying the geometry (ends, heads, size) while the model supplies or checks the
 * kind; see `combine`.
 */
class LocalInterpreter : public VisionInterpreter {
 public:
  /** Who decided what a region is. */
  enum class Decision {
    /** The model is off, or not sure (under `ShapeModel::confident`) or has no class of ours: `sketch` alone. */
    sketch_only,
    /** Both read the same kind. */
    agree,
    /**
     * `sketch` read nothing and the model is sure (`ShapeModel::sure`): a closed shape, whose box the
     * planner takes from the ink, or an arrow, whose ends come from the longest traced stroke and whose
     * head is at the end with clearly more ink round it.
     */
    model_supplies,
    /** The model reads writing, or a kind `sketch` doesn't: shown as drawn. */
    model_vetoes,
  };

  /** One region's reading, for `interpret` and for `inkcast debug`. */
  struct Reading {
    /** What the region is taken to be, with `sketch`'s geometry. */
    sketch::Recognition recognition;
    sketch::Kind sketch_kind = sketch::Kind::unknown;
    std::optional<ShapeGuess> guess;
    Decision decision = Decision::sketch_only;
  };

  /** Read one region of `input`. */
  [[nodiscard]] Reading read_region(const InterpretInput& input, const ink::Region& region) const;

  /** The rule that joins `sketch`'s reading with the model's guess, a pure function so tests can drive it. */
  [[nodiscard]] static Reading combine(const sketch::Recognition& sketch_read, const std::optional<ShapeGuess>& guess);

  [[nodiscard]] static std::string_view describe(Decision decision);

  /** `--no-shape-model` clears it: `sketch` alone, to compare. */
  bool use_shape_model = true;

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
