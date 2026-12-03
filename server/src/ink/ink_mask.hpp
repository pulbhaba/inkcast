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

/** The same page with no ink on it: the "previous" page for a session's first frame, so all its ink is new. */
inline InkMask without_ink(const InkMask& page) {
  return {{page.ink.width, page.ink.height, image::Bytes(page.ink.bits.size(), 0)}, page.paper};
}

}  // namespace inkcast::ink
