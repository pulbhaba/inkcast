#include "image/components.hpp"

#include <algorithm>
#include <cstddef>

namespace inkcast::image {

namespace {

struct Pixel {
  int x = 0;
  int y = 0;
};

/** Flood-fills one component from `seed`, labelling it `label`, and returns its box and size. */
Component fill(const Mask& mask, Pixel seed, std::int32_t label, std::vector<std::int32_t>& labels,
               std::vector<Pixel>& stack) {
  int left = seed.x;
  int top = seed.y;
  int right = seed.x;
  int bottom = seed.y;
  int count = 0;
  stack.assign(1, seed);
  labels[pixel_index(seed.x, seed.y, mask.width)] = label;
  while (!stack.empty()) {
    const Pixel pixel = stack.back();
    stack.pop_back();
    ++count;
    left = std::min(left, pixel.x);
    top = std::min(top, pixel.y);
    right = std::max(right, pixel.x);
    bottom = std::max(bottom, pixel.y);
    for (int dy = -1; dy <= 1; ++dy) {
      for (int dx = -1; dx <= 1; ++dx) {
        const Pixel next{pixel.x + dx, pixel.y + dy};
        if (next.x < 0 || next.y < 0 || next.x >= mask.width || next.y >= mask.height) {
          continue;
        }
        const auto index = pixel_index(next.x, next.y, mask.width);
        if (mask.bits[index] != 0 && labels[index] == 0) {
          labels[index] = label;
          stack.push_back(next);
        }
      }
    }
  }
  return {{left, top, right - left + 1, bottom - top + 1}, count};
}

}  // namespace

Components label_components(const Mask& mask) {
  Components result{std::vector<std::int32_t>(mask.bits.size(), 0), {}};
  std::vector<Pixel> stack;
  for (int y = 0; y < mask.height; ++y) {
    for (int x = 0; x < mask.width; ++x) {
      const auto index = pixel_index(x, y, mask.width);
      if (mask.bits[index] != 0 && result.labels[index] == 0) {
        const auto label = static_cast<std::int32_t>(result.components.size() + 1);
        result.components.push_back(fill(mask, {x, y}, label, result.labels, stack));
      }
    }
  }
  return result;
}

Mask without_small_components(const Mask& mask, int min_pixels) {
  const auto found = label_components(mask);
  Mask kept{mask.width, mask.height, Bytes(mask.bits.size(), 0)};
  for (std::size_t i = 0; i < kept.bits.size(); ++i) {
    const auto label = found.labels[i];
    if (label != 0 && found.components[static_cast<std::size_t>(label - 1)].pixel_count >= min_pixels) {
      kept.bits[i] = 1;
    }
  }
  return kept;
}

}  // namespace inkcast::image
