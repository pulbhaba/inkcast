#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace inkcast::image {

using Bytes = std::vector<std::uint8_t>;

/** Interleaved 8-bit RGB, row by row, no padding: pixel (x, y) starts at `3 * (y * width + x)`. */
struct RgbImage {
  int width = 0;
  int height = 0;
  Bytes pixels;
};

/** 8-bit single channel, row by row, no padding. */
struct GrayImage {
  int width = 0;
  int height = 0;
  Bytes pixels;
};

/** A box in whole pixels; it covers `x <= px < x + width` and `y <= py < y + height`. */
struct PixelBox {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;

  [[nodiscard]] int right() const { return x + width; }
  [[nodiscard]] int bottom() const { return y + height; }
};

/** Offset of pixel (x, y) in a row-major image `width` pixels wide. */
inline std::size_t pixel_index(int x, int y, int width) {
  return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
}

}  // namespace inkcast::image
