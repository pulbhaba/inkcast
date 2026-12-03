#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace inkcast::sketch::raster {

struct Pixel {
  int x = 0;
  int y = 0;
};

/** A working image, one byte per pixel, 1 where set and 0 elsewhere. */
struct Grid {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> bits;

  Grid() = default;
  Grid(int w, int h) : width(w), height(h), bits(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0) {}

  [[nodiscard]] std::size_t index(int x, int y) const {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
  }
  /** Whether (x, y) is set; outside the grid nothing is. */
  [[nodiscard]] bool at(int x, int y) const {
    return x >= 0 && y >= 0 && x < width && y < height && bits[index(x, y)] != 0;
  }
  void set(int x, int y) { bits[index(x, y)] = 1; }
};

/** A connected set of pixels of one value, and whether it reaches the grid's edge. */
struct Blob {
  std::vector<Pixel> pixels;
  bool touches_edge = false;
};

/** The connected sets of pixels whose value is `value`, largest first. Eight neighbours count when `diagonal`, else four. */
std::vector<Blob> blobs(const Grid& grid, std::uint8_t value, bool diagonal);

/** Every pixel within `radius` of a set pixel, by a near-Euclidean distance. */
Grid dilate(const Grid& grid, int radius);

/** The pixels plus every unset pixel of `walls` within `steps` four-neighbour steps of them, never crossing a set one. */
std::vector<Pixel> grow_within(const std::vector<Pixel>& pixels, const Grid& walls, int steps);

/** Twice the set pixels over the edge pixels: the width of thin strokes. */
double stroke_width(const Grid& grid);

/** The corners of the convex hull of the pixels' centres, in order. */
std::vector<Pixel> convex_hull(std::vector<Pixel> pixels);

}  // namespace inkcast::sketch::raster
