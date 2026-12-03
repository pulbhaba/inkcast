#pragma once

#include <span>

#include "image/image.hpp"
#include "ink/region_diff.hpp"

namespace inkcast::ink {

/**
 * The image the model sees: the page scaled to `long_side` pixels on its longer side, with a
 * numbered box around each region so the model can answer in region numbers instead of coordinates.
 */
struct MarkedImage {
  int long_side = 1200;

  /** Returns the marked page as a JPEG. `regions` are in the page's own pixels. */
  [[nodiscard]] image::Bytes render(const image::RgbImage& page, std::span<const Region> regions) const;
};

}  // namespace inkcast::ink
