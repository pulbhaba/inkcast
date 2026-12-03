#include "ink/ink_extractor.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace inkcast::ink {

namespace {

using image::pixel_index;

image::GrayImage to_gray(const image::RgbImage& page) {
  image::GrayImage gray{page.width, page.height, image::Bytes(page.pixels.size() / 3)};
  for (std::size_t i = 0; i < gray.pixels.size(); ++i) {
    const unsigned r = page.pixels[i * 3];
    const unsigned g = page.pixels[i * 3 + 1];
    const unsigned b = page.pixels[i * 3 + 2];
    gray.pixels[i] = static_cast<std::uint8_t>((77 * r + 150 * g + 29 * b) >> 8U);
  }
  return gray;
}

/** The given percentile of each cell's grey levels, from a 256-bin histogram per cell. */
PaperGrid paper_grid(const image::GrayImage& gray, int cell_size, int percentile) {
  PaperGrid grid{cell_size, (gray.width + cell_size - 1) / cell_size, (gray.height + cell_size - 1) / cell_size, {}};
  grid.brightness.resize(static_cast<std::size_t>(grid.columns) * static_cast<std::size_t>(grid.rows));
  for (int row = 0; row < grid.rows; ++row) {
    for (int column = 0; column < grid.columns; ++column) {
      std::array<int, 256> histogram{};
      const int x_end = std::min(gray.width, (column + 1) * cell_size);
      const int y_end = std::min(gray.height, (row + 1) * cell_size);
      for (int y = row * cell_size; y < y_end; ++y) {
        for (int x = column * cell_size; x < x_end; ++x) {
          ++histogram[gray.pixels[pixel_index(x, y, gray.width)]];
        }
      }
      const int total = (x_end - column * cell_size) * (y_end - row * cell_size);
      const int wanted = total * percentile / 100;
      int seen = 0;
      int level = 0;
      while (level < 255 && seen + histogram[static_cast<std::size_t>(level)] <= wanted) {
        seen += histogram[static_cast<std::size_t>(level)];
        ++level;
      }
      grid.brightness[pixel_index(column, row, grid.columns)] = static_cast<std::uint8_t>(level);
    }
  }
  return grid;
}

/** Paper brightness at a pixel, interpolated between the centres of the four nearest cells. */
double paper_at(const PaperGrid& grid, int x, int y) {
  const double gx = std::clamp((x + 0.5) / grid.cell_size - 0.5, 0.0, grid.columns - 1.0);
  const double gy = std::clamp((y + 0.5) / grid.cell_size - 0.5, 0.0, grid.rows - 1.0);
  const int x0 = static_cast<int>(gx);
  const int y0 = static_cast<int>(gy);
  const int x1 = std::min(x0 + 1, grid.columns - 1);
  const int y1 = std::min(y0 + 1, grid.rows - 1);
  const double tx = gx - x0;
  const double ty = gy - y0;
  auto cell = [&grid](int column, int row) { return static_cast<double>(grid.brightness[pixel_index(column, row, grid.columns)]); };
  const double top = cell(x0, y0) + (cell(x1, y0) - cell(x0, y0)) * tx;
  const double bottom = cell(x0, y1) + (cell(x1, y1) - cell(x0, y1)) * tx;
  return top + (bottom - top) * ty;
}

}  // namespace

InkMask InkExtractor::extract(const image::RgbImage& page) const {
  const auto gray = to_gray(page);
  auto paper = paper_grid(gray, cell_size, paper_percentile);
  image::Mask ink{gray.width, gray.height, image::Bytes(gray.pixels.size(), 0)};
  for (int y = 0; y < gray.height; ++y) {
    for (int x = 0; x < gray.width; ++x) {
      const auto index = pixel_index(x, y, gray.width);
      const double background = paper_at(paper, x, y);
      const double darkness = background - gray.pixels[index];
      if (darkness >= min_absolute_darkness && darkness >= background * min_relative_darkness) {
        ink.bits[index] = 1;
      }
    }
  }
  return {image::without_small_components(ink, min_speck_pixels), std::move(paper)};
}

}  // namespace inkcast::ink
