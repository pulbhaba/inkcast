#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "image/components.hpp"
#include "ink/region_diff.hpp"

namespace inkcast::ink {

/** One drawing's new ink, cut from the page's: a shape's outline, an arrow, a word, a ring with its digit. */
struct Drawing {
  image::PixelBox box;
  /** The drawing's own ink, `box.width` by `box.height`, 1 where the ink is. */
  image::Mask ink;
  int pixel_count = 0;
  /** The index, in the same list, of the new drawing whose closed shape encloses this one. */
  std::optional<std::size_t> inside_drawing;
  /** Or, when no new shape encloses it, the number of the `known` region whose old shape does. */
  std::optional<int> inside_known;
};

/**
 * Splits new ink into drawings, as `RegionDiff` describes: closed shapes apart from the strokes
 * touching them, broken strokes joined, arrowheads kept with their shafts, what's inside a shape
 * apart from it, and letters grouped into words. `new_ink` holds only the ink to split (no edge
 * fragments or specks); `walls` is the new ink with its specks, which help close a faint shape's
 * outline. `old_ink`, when given, is the old ink, whose closed shapes may enclose new
 * ink. Every ink pixel ends up in exactly one drawing.
 */
[[nodiscard]] std::vector<Drawing> split_drawings(const RegionDiff& settings, const image::Mask& new_ink,
                                                  const image::Mask& walls, const image::Mask* old_ink,
                                                  std::span<const Region> known);

}  // namespace inkcast::ink
