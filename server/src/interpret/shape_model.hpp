#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "sketch/sketch.hpp"

namespace inkcast::interpret {

/** The weights of the shape model (`third_party/shape_cnn/shape_cnn.bin`), embedded in the binary. */
[[nodiscard]] std::span<const unsigned char> shape_model_bytes();

/** What the shape model thinks one drawing is. */
struct ShapeGuess {
  /** Its class as a `sketch` kind: curved connector is `curve`, elbow connector `elbow`. `unknown` for writing. */
  sketch::Kind kind = sketch::Kind::unknown;
  bool writing = false;
  /** 0 to 1: how sure the model is of its top class. */
  float probability = 0;
};

/**
 * The shape CNN from the shape-recognition project (MIT), run in plain C++. It reads a drawing's own
 * ink mask: one drawing, `bits` nonzero where there is ink. One drawing takes a few tens of
 * milliseconds. It is loaded on first use and is safe to call from several threads.
 */
class ShapeModel {
 public:
  /** The model's answer below which it is "not sure", and the reader keeps what `sketch` said. */
  static constexpr float confident = 0.6F;
  /**
   * What it takes for the model alone to make something of ink `sketch` read as nothing: a shape or
   * an arrow where there would be ink as drawn. Stricter than `confident`, since nothing checks it.
   */
  static constexpr float sure = 0.8F;

  [[nodiscard]] static const ShapeModel& instance();

  /** The top class of the drawing; empty when the bitmap has no ink. */
  [[nodiscard]] std::optional<ShapeGuess> classify(int width, int height, std::span<const std::uint8_t> bits) const;

 private:
  ShapeModel();
  struct Impl;
  std::shared_ptr<const Impl> impl_;
};

}  // namespace inkcast::interpret
