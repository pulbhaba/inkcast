#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "image/image.hpp"

namespace inkcast::image {

/** A binary mask: one byte per pixel, 1 where set, 0 elsewhere. Row by row, no padding. */
struct Mask {
  int width = 0;
  int height = 0;
  Bytes bits;
};

struct Component {
  PixelBox box;
  int pixel_count = 0;
};

/** 8-connected components of a mask. `labels` holds 0 for unset pixels and `i + 1` for a pixel of `components[i]`. */
struct Components {
  std::vector<std::int32_t> labels;
  std::vector<Component> components;
};

Components label_components(const Mask& mask);

/** Clears every 8-connected component smaller than `min_pixels`. */
Mask without_small_components(const Mask& mask, int min_pixels);

}  // namespace inkcast::image
