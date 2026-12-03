#pragma once

#include <cstdint>
#include <vector>

#include "image/components.hpp"

namespace inkcast::ink {

/**
 * The paper's brightness, one value per square cell of the page: what the page would look like
 * with no ink on it. Comparing two grids tells a lighting change or a hand from new ink.
 */
struct PaperGrid {
  int cell_size = 0;
  int columns = 0;
  int rows = 0;
  std::vector<std::uint8_t> brightness;
};

/** Where the ink is on one flattened page, plus the paper brightness it was measured against. */
struct InkMask {
  image::Mask ink;
  PaperGrid paper;
};

}  // namespace inkcast::ink
