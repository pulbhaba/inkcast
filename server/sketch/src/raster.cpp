#include "raster.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace inkcast::sketch::raster {

namespace {

/** Twice the signed area of the triangle o, a, b: positive when it turns left. */
std::int64_t cross(const Pixel& o, const Pixel& a, const Pixel& b) {
  return static_cast<std::int64_t>(a.x - o.x) * (b.y - o.y) - static_cast<std::int64_t>(a.y - o.y) * (b.x - o.x);
}

}  // namespace

std::vector<Blob> blobs(const Grid& grid, std::uint8_t value, bool diagonal) {
  std::vector<std::uint8_t> seen(grid.bits.size(), 0);
  std::vector<Blob> found;
  std::vector<Pixel> stack;
  for (int y = 0; y < grid.height; ++y) {
    for (int x = 0; x < grid.width; ++x) {
      if (grid.bits[grid.index(x, y)] != value || seen[grid.index(x, y)] != 0) {
        continue;
      }
      Blob blob;
      stack.assign(1, {x, y});
      seen[grid.index(x, y)] = 1;
      while (!stack.empty()) {
        const Pixel pixel = stack.back();
        stack.pop_back();
        blob.pixels.push_back(pixel);
        blob.touches_edge = blob.touches_edge || pixel.x == 0 || pixel.y == 0 || pixel.x == grid.width - 1 ||
                            pixel.y == grid.height - 1;
        for (int dy = -1; dy <= 1; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            const Pixel next{pixel.x + dx, pixel.y + dy};
            if ((dx == 0 && dy == 0) || (!diagonal && dx != 0 && dy != 0) || next.x < 0 || next.y < 0 ||
                next.x >= grid.width || next.y >= grid.height) {
              continue;
            }
            const auto index = grid.index(next.x, next.y);
            if (grid.bits[index] == value && seen[index] == 0) {
              seen[index] = 1;
              stack.push_back(next);
            }
          }
        }
      }
      found.push_back(std::move(blob));
    }
  }
  std::ranges::sort(found, [](const Blob& a, const Blob& b) { return a.pixels.size() > b.pixels.size(); });
  return found;
}

Grid dilate(const Grid& grid, int radius) {
  // A 3-4 chamfer distance transform: a forward and a backward pass give each pixel's distance to
  // the nearest set pixel, within a few percent of the true distance in any direction.
  constexpr int straight = 3;
  constexpr int diagonal = 4;
  const int far = straight * (grid.width + grid.height + 2);
  std::vector<int> distance(grid.bits.size());
  for (std::size_t i = 0; i < distance.size(); ++i) {
    distance[i] = grid.bits[i] != 0 ? 0 : far;
  }
  const auto relax = [&](int x, int y, int dx, int dy, int cost) {
    const int nx = x + dx;
    const int ny = y + dy;
    if (nx >= 0 && ny >= 0 && nx < grid.width && ny < grid.height) {
      auto& here = distance[grid.index(x, y)];
      here = std::min(here, distance[grid.index(nx, ny)] + cost);
    }
  };
  for (int y = 0; y < grid.height; ++y) {
    for (int x = 0; x < grid.width; ++x) {
      relax(x, y, -1, 0, straight);
      relax(x, y, 0, -1, straight);
      relax(x, y, -1, -1, diagonal);
      relax(x, y, 1, -1, diagonal);
    }
  }
  for (int y = grid.height - 1; y >= 0; --y) {
    for (int x = grid.width - 1; x >= 0; --x) {
      relax(x, y, 1, 0, straight);
      relax(x, y, 0, 1, straight);
      relax(x, y, 1, 1, diagonal);
      relax(x, y, -1, 1, diagonal);
    }
  }
  Grid out(grid.width, grid.height);
  for (std::size_t i = 0; i < distance.size(); ++i) {
    out.bits[i] = distance[i] <= straight * radius ? 1 : 0;
  }
  return out;
}

std::vector<Pixel> grow_within(const std::vector<Pixel>& pixels, const Grid& walls, int steps) {
  // Breadth first, one ring of steps at a time.
  std::vector<std::uint8_t> seen(walls.bits.size(), 0);
  std::vector<Pixel> grown = pixels;
  for (const auto& pixel : pixels) {
    seen[walls.index(pixel.x, pixel.y)] = 1;
  }
  std::size_t ring_start = 0;
  for (int step = 0; step < steps; ++step) {
    const std::size_t ring_end = grown.size();
    for (std::size_t i = ring_start; i < ring_end; ++i) {
      const Pixel pixel = grown[i];
      for (const Pixel next : {Pixel{pixel.x - 1, pixel.y}, Pixel{pixel.x + 1, pixel.y}, Pixel{pixel.x, pixel.y - 1},
                               Pixel{pixel.x, pixel.y + 1}}) {
        if (next.x < 0 || next.y < 0 || next.x >= walls.width || next.y >= walls.height) {
          continue;
        }
        const auto index = walls.index(next.x, next.y);
        if (seen[index] == 0 && walls.bits[index] == 0) {
          seen[index] = 1;
          grown.push_back(next);
        }
      }
    }
    ring_start = ring_end;
  }
  return grown;
}

double stroke_width(const Grid& grid) {
  int set = 0;
  int edge = 0;
  for (int y = 0; y < grid.height; ++y) {
    for (int x = 0; x < grid.width; ++x) {
      if (grid.at(x, y)) {
        ++set;
        edge += !grid.at(x - 1, y) || !grid.at(x + 1, y) || !grid.at(x, y - 1) || !grid.at(x, y + 1) ? 1 : 0;
      }
    }
  }
  return edge == 0 ? 1.0 : std::max(1.0, 2.0 * set / edge);
}

std::vector<Pixel> convex_hull(std::vector<Pixel> pixels) {
  // Only the leftmost and rightmost pixel of each row can be corners.
  if (pixels.size() > 64) {
    const auto [lowest, highest] = std::ranges::minmax(pixels, {}, &Pixel::y);
    const auto rows = static_cast<std::size_t>(highest.y - lowest.y + 1);
    std::vector<Pixel> left(rows, {std::numeric_limits<int>::max(), 0});
    std::vector<Pixel> right(rows, {std::numeric_limits<int>::min(), 0});
    for (const auto& pixel : pixels) {
      const auto row = static_cast<std::size_t>(pixel.y - lowest.y);
      left[row] = pixel.x < left[row].x ? pixel : left[row];
      right[row] = pixel.x > right[row].x ? pixel : right[row];
    }
    pixels.clear();
    for (std::size_t row = 0; row < rows; ++row) {
      if (left[row].x != std::numeric_limits<int>::max()) {
        pixels.push_back(left[row]);
        pixels.push_back(right[row]);
      }
    }
  }
  std::ranges::sort(pixels, [](const Pixel& a, const Pixel& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
  if (pixels.size() < 3) {
    return pixels;
  }
  // Andrew's monotone chain: the lower hull left to right, then the upper hull back.
  std::vector<Pixel> hull(2 * pixels.size());
  std::size_t k = 0;
  for (const auto& pixel : pixels) {
    while (k >= 2 && cross(hull[k - 2], hull[k - 1], pixel) <= 0) {
      --k;
    }
    hull[k++] = pixel;
  }
  for (std::size_t i = pixels.size() - 1, lower = k + 1; i-- > 0;) {
    while (k >= lower && cross(hull[k - 2], hull[k - 1], pixels[i]) <= 0) {
      --k;
    }
    hull[k++] = pixels[i];
  }
  hull.resize(k - 1);
  return hull;
}

}  // namespace inkcast::sketch::raster
