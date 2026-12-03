#pragma once

#include "image/image.hpp"
#include "ink/ink_mask.hpp"

namespace inkcast::ink {

/**
 * Finds the ink on a flattened page. The paper brightness is estimated per cell (a high percentile,
 * so thin strokes don't pull it down) and interpolated between cells, and a pixel is ink when it is
 * clearly darker than the paper around it. That follows uneven lighting across the page.
 */
struct InkExtractor {
  /** Side of a paper cell in pixels; much wider than a pen stroke. */
  int cell_size = 32;
  /** Percentile of a cell's grey levels taken as its paper brightness. */
  int paper_percentile = 90;
  /** Ink is at least this fraction darker than the paper behind it... */
  double min_relative_darkness = 0.25;
  /** ...and at least this many grey levels darker, so noise in dark areas isn't ink. */
  int min_absolute_darkness = 16;
  /** Connected specks smaller than this many pixels are dropped as dust or noise. */
  int min_speck_pixels = 12;

  [[nodiscard]] InkMask extract(const image::RgbImage& page) const;
};

}  // namespace inkcast::ink
