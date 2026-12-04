#include "ink/drawing_split.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <utility>

#include "sketch/sketch.hpp"

namespace inkcast::ink {

namespace {

using image::Mask;
using image::pixel_index;
using image::PixelBox;

int gap(const PixelBox& a, const PixelBox& b) {
  const int dx = std::max(a.x, b.x) - std::min(a.right(), b.right());
  const int dy = std::max(a.y, b.y) - std::min(a.bottom(), b.bottom());
  return std::max({dx, dy, 0});
}

PixelBox enclosing(const PixelBox& a, const PixelBox& b) {
  if (a.width == 0) {
    return b;
  }
  const int x = std::min(a.x, b.x);
  const int y = std::min(a.y, b.y);
  return {x, y, std::max(a.right(), b.right()) - x, std::max(a.bottom(), b.bottom()) - y};
}

double iou(const PixelBox& a, const PixelBox& b) {
  const double overlap = std::max(0, std::min(a.right(), b.right()) - std::max(a.x, b.x)) *
                         static_cast<double>(std::max(0, std::min(a.bottom(), b.bottom()) - std::max(a.y, b.y)));
  const double both = static_cast<double>(a.width) * a.height + static_cast<double>(b.width) * b.height - overlap;
  return overlap > 0 ? overlap / both : 0;
}

/** The box of a stroke's centre line, in whole pixels. */
PixelBox box_of(const sketch::Stroke& stroke) {
  double left = stroke.points[0].x;
  double right = left;
  double top = stroke.points[0].y;
  double bottom = top;
  for (const auto& point : stroke.points) {
    left = std::min(left, point.x);
    right = std::max(right, point.x);
    top = std::min(top, point.y);
    bottom = std::max(bottom, point.y);
  }
  const int x = static_cast<int>(std::floor(left));
  const int y = static_cast<int>(std::floor(top));
  return {x, y, static_cast<int>(std::ceil(right)) - x + 1, static_cast<int>(std::ceil(bottom)) - y + 1};
}

constexpr int far_thirds = std::numeric_limits<std::uint16_t>::max();

/**
 * Distance from every pixel to the nearest set pixel of `seeds`, `width` by `height`, in thirds of
 * a pixel (a 3-4 chamfer distance), at most `far_thirds`.
 */
std::vector<int> chamfer(const std::vector<std::uint8_t>& seeds, int width, int height) {
  // A one-pixel border of far pixels spares the passes their bounds checks.
  const int stride = width + 2;
  std::vector<int> d(static_cast<std::size_t>(stride) * static_cast<std::size_t>(height + 2), far_thirds);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      if (seeds[pixel_index(x, y, width)] != 0) {
        d[pixel_index(x + 1, y + 1, stride)] = 0;
      }
    }
  }
  const auto up = static_cast<std::ptrdiff_t>(stride);
  for (int y = 1; y <= height; ++y) {
    int* p = d.data() + pixel_index(1, y, stride);
    for (int x = 0; x < width; ++x, ++p) {
      *p = std::min({*p, p[-1] + 3, p[-up - 1] + 4, p[-up] + 3, p[-up + 1] + 4});
    }
  }
  for (int y = height; y >= 1; --y) {
    int* p = d.data() + pixel_index(width, y, stride);
    for (int x = 0; x < width; ++x, --p) {
      *p = std::min({*p, p[1] + 3, p[up + 1] + 4, p[up] + 3, p[up - 1] + 4});
    }
  }
  std::vector<int> out(seeds.size());
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      out[pixel_index(x, y, width)] = std::min(d[pixel_index(x + 1, y + 1, stride)], far_thirds);
    }
  }
  return out;
}

/** A closed shape: the paper it encloses, and how far pixels near it are from the middle of its outline. */
struct Shape {
  /** The box of the outline's middle: a traced stroke's centre line, or the shape's filled inside. */
  PixelBox line_box;
  /** The area the grids below cover: the line's box grown by a margin, clipped to the page. */
  PixelBox box;
  /** Distance to the middle of the outline, in thirds of a pixel. */
  std::vector<std::uint16_t> thirds;
  /** 1 inside the shape. */
  std::vector<std::uint8_t> inside;
  long long area = 0;

  [[nodiscard]] bool covers(int x, int y) const {
    return x >= box.x && y >= box.y && x < box.right() && y < box.bottom();
  }
  [[nodiscard]] bool contains(int x, int y) const {
    return covers(x, y) && inside[pixel_index(x - box.x, y - box.y, box.width)] != 0;
  }
  [[nodiscard]] double distance(int x, int y) const {
    return covers(x, y) ? thirds[pixel_index(x - box.x, y - box.y, box.width)] / 3.0
                        : std::numeric_limits<double>::infinity();
  }
};

Shape shape_of(const sketch::Stroke& stroke, int margin, int page_width, int page_height) {
  Shape shape;
  shape.line_box = box_of(stroke);
  const int left = std::max(0, shape.line_box.x - margin);
  const int top = std::max(0, shape.line_box.y - margin);
  const int right = std::min(page_width, shape.line_box.right() + margin);
  const int bottom = std::min(page_height, shape.line_box.bottom() + margin);
  shape.box = {left, top, std::max(0, right - left), std::max(0, bottom - top)};
  const int w = shape.box.width;
  const int h = shape.box.height;
  const auto size = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
  std::vector<std::uint8_t> line(size, 0);
  const auto& points = stroke.points;
  const std::size_t n = points.size();
  for (std::size_t i = 0; i < n; ++i) {
    const auto& a = points[i];
    const auto& b = points[(i + 1) % n];
    const int steps = std::max(1, static_cast<int>(std::ceil(std::max(std::abs(b.x - a.x), std::abs(b.y - a.y)))));
    for (int s = 0; s <= steps; ++s) {
      const double t = static_cast<double>(s) / steps;
      const int x = static_cast<int>(std::lround(a.x + (b.x - a.x) * t)) - shape.box.x;
      const int y = static_cast<int>(std::lround(a.y + (b.y - a.y) * t)) - shape.box.y;
      if (x >= 0 && y >= 0 && x < w && y < h) {
        line[pixel_index(x, y, w)] = 1;
      }
    }
  }
  const auto d = chamfer(line, w, h);
  shape.thirds.assign(d.begin(), d.end());
  // Even-odd fill of the polygon, row by row through pixel centres.
  shape.inside.assign(size, 0);
  std::vector<double> crossings;
  for (int y = 0; y < h; ++y) {
    const double row = y + shape.box.y;
    crossings.clear();
    for (std::size_t i = 0; i < n; ++i) {
      const auto& a = points[i];
      const auto& b = points[(i + 1) % n];
      if ((a.y <= row) != (b.y <= row)) {
        crossings.push_back(a.x + (row - a.y) * (b.x - a.x) / (b.y - a.y));
      }
    }
    std::ranges::sort(crossings);
    for (std::size_t k = 0; k + 1 < crossings.size(); k += 2) {
      const int from = std::max(0, static_cast<int>(std::ceil(crossings[k])) - shape.box.x);
      const int to = std::min(w - 1, static_cast<int>(std::floor(crossings[k + 1])) - shape.box.x);
      for (int x = from; x <= to; ++x) {
        shape.inside[pixel_index(x, y, w)] = 1;
        ++shape.area;
      }
    }
  }
  return shape;
}

/**
 * Whether a traced shape's line runs out from its inside and back, as when the tracer took a
 * connector into a box's outline: the line's box reaches well past the rows and columns where the
 * inside is at least `solid` pixels across.
 */
bool runs_out(const Shape& shape, double solid, double slack) {
  const int w = shape.box.width;
  const int h = shape.box.height;
  std::vector<int> row_fill(static_cast<std::size_t>(h), 0);
  std::vector<int> column_fill(static_cast<std::size_t>(w), 0);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      if (shape.inside[pixel_index(x, y, w)] != 0) {
        ++row_fill[static_cast<std::size_t>(y)];
        ++column_fill[static_cast<std::size_t>(x)];
      }
    }
  }
  const auto span = [solid](const std::vector<int>& fill) {
    int first = -1;
    int last = -1;
    for (int i = 0; i < static_cast<int>(fill.size()); ++i) {
      if (fill[static_cast<std::size_t>(i)] >= solid) {
        first = first < 0 ? i : first;
        last = i;
      }
    }
    return last - first + 1;
  };
  return span(column_fill) < shape.line_box.width - slack || span(row_fill) < shape.line_box.height - slack;
}

/**
 * A shape the tracer didn't close (a faint side, or a barb that took the outline's continuation):
 * paper the ink encloses once gaps up to `bridge` px wide are closed, grown back to the ink. Its
 * outline's middle is where the inside and the paper outside are equally far.
 */
std::optional<Shape> enclosed_shape(const Mask& ink, const std::vector<std::size_t>& hole, const PixelBox& hole_box,
                                    int bridge, double pen, int margin) {
  Shape shape;
  const int left = std::max(0, hole_box.x - bridge - margin);
  const int top = std::max(0, hole_box.y - bridge - margin);
  const int right = std::min(ink.width, hole_box.right() + bridge + margin);
  const int bottom = std::min(ink.height, hole_box.bottom() + bridge + margin);
  shape.box = {left, top, right - left, bottom - top};
  const int w = shape.box.width;
  const int h = shape.box.height;
  const auto size = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
  const auto local = [&](std::size_t page) {
    const int x = static_cast<int>(page % static_cast<std::size_t>(ink.width));
    const int y = static_cast<int>(page / static_cast<std::size_t>(ink.width));
    return pixel_index(x - left, y - top, w);
  };
  const auto inked = [&](std::size_t i) {
    const int x = static_cast<int>(i % static_cast<std::size_t>(w)) + left;
    const int y = static_cast<int>(i / static_cast<std::size_t>(w)) + top;
    return ink.bits[pixel_index(x, y, ink.width)] != 0;
  };
  std::vector<std::uint8_t> grown(size, 0);
  for (const auto i : hole) {
    grown[local(i)] = 1;
  }
  const auto to_hole = chamfer(grown, w, h);
  for (std::size_t i = 0; i < size; ++i) {
    grown[i] = grown[i] != 0 || (!inked(i) && to_hole[i] <= 3 * bridge) ? 1 : 0;
  }
  // Everything the grown paper encloses is inside, ink in it included; the rest is outside.
  std::vector<std::uint8_t> outside(size, 0);
  std::vector<std::size_t> stack;
  const auto reach_out = [&](int x, int y) {
    const auto i = pixel_index(x, y, w);
    if (outside[i] == 0 && grown[i] == 0) {
      outside[i] = 1;
      stack.push_back(i);
    }
  };
  for (int x = 0; x < w; ++x) {
    reach_out(x, 0);
    reach_out(x, h - 1);
  }
  for (int y = 0; y < h; ++y) {
    reach_out(0, y);
    reach_out(w - 1, y);
  }
  while (!stack.empty()) {
    const auto i = stack.back();
    stack.pop_back();
    const int x = static_cast<int>(i % static_cast<std::size_t>(w));
    const int y = static_cast<int>(i / static_cast<std::size_t>(w));
    if (x > 0) {
      reach_out(x - 1, y);
    }
    if (y > 0) {
      reach_out(x, y - 1);
    }
    if (x + 1 < w) {
      reach_out(x + 1, y);
    }
    if (y + 1 < h) {
      reach_out(x, y + 1);
    }
  }
  std::vector<std::uint8_t> paper_outside(size, 0);
  shape.inside.assign(size, 0);
  PixelBox filled;
  for (std::size_t i = 0; i < size; ++i) {
    paper_outside[i] = outside[i] != 0 && !inked(i) ? 1 : 0;
    if (outside[i] == 0) {
      shape.inside[i] = 1;
      ++shape.area;
      filled = enclosing(filled, {static_cast<int>(i % static_cast<std::size_t>(w)) + left,
                                  static_cast<int>(i / static_cast<std::size_t>(w)) + top, 1, 1});
    }
  }
  if (shape.area == 0) {
    return std::nullopt;
  }
  shape.line_box = filled;
  const auto to_inside = chamfer(grown, w, h);
  const auto to_outside = chamfer(paper_outside, w, h);
  const int half_pen = static_cast<int>(std::lround(1.5 * pen));
  shape.thirds.resize(size);
  for (std::size_t i = 0; i < size; ++i) {
    const int middle = std::max(to_inside[i], to_outside[i]) - half_pen;
    shape.thirds[i] = static_cast<std::uint16_t>(std::clamp(middle, 0, far_thirds));
  }
  return shape;
}

/**
 * The shapes in some ink, biggest first: closed strokes big enough to be shapes rather than letter
 * loops, then paper that `walls` (the ink with its specks) encloses that no such stroke accounts for.
 */
std::vector<Shape> shapes_in(const RegionDiff& settings, const Mask& ink, const Mask& walls,
                             const sketch::Tracing& tracing, int margin) {
  const double pen = std::max(2.0, tracing.stroke_width);
  const double reach = settings.outline_widths * pen + 1;
  std::vector<Shape> shapes;
  for (const auto& stroke : tracing.strokes) {
    if (!stroke.closed || stroke.points.size() < 3) {
      continue;
    }
    const auto box = box_of(stroke);
    if (std::max(box.width, box.height) >= settings.min_shape_pixels) {
      auto shape = shape_of(stroke, margin, ink.width, ink.height);
      if (!runs_out(shape, 2 * pen, 4 * pen)) {
        shapes.push_back(std::move(shape));
      }
    }
  }
  // Holes are found on a coarser grid, a cell inked where any of its pixels is, to keep the work small.
  const int bridge = std::max(1, static_cast<int>(std::lround(settings.close_gap_widths * pen)));
  const int cell = std::max(1, bridge / 4);
  const int columns = (ink.width + cell - 1) / cell;
  const int rows = (ink.height + cell - 1) / cell;
  std::vector<std::uint8_t> coarse(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows), 0);
  for (int y = 0; y < ink.height; ++y) {
    for (int x = 0; x < ink.width; ++x) {
      if (walls.bits[pixel_index(x, y, ink.width)] != 0) {
        coarse[pixel_index(x / cell, y / cell, columns)] = 1;
      }
    }
  }
  const int coarse_bridge = (bridge + cell - 1) / cell;
  const auto to_ink = chamfer(coarse, columns, rows);
  Mask paper{columns, rows, image::Bytes(coarse.size(), 0)};
  for (std::size_t i = 0; i < paper.bits.size(); ++i) {
    paper.bits[i] = to_ink[i] > 3 * coarse_bridge ? 1 : 0;
  }
  const auto holes = image::label_components(paper);
  const auto candidate = [&](const image::Component& hole) {
    const auto& box = hole.box;
    return box.x > 0 && box.y > 0 && box.right() < columns && box.bottom() < rows &&
           (std::max(box.width, box.height) + 2 * coarse_bridge) * cell >= settings.min_shape_pixels;
  };
  std::vector<std::vector<std::size_t>> pixels(holes.components.size());
  for (std::size_t c = 0; c < holes.components.size(); ++c) {
    const auto& box = holes.components[c].box;
    if (!candidate(holes.components[c])) {
      continue;
    }
    for (int cy = box.y; cy < box.bottom(); ++cy) {
      for (int cx = box.x; cx < box.right(); ++cx) {
        if (holes.labels[pixel_index(cx, cy, columns)] != static_cast<std::int32_t>(c + 1)) {
          continue;
        }
        for (int y = cy * cell; y < std::min(ink.height, (cy + 1) * cell); ++y) {
          for (int x = cx * cell; x < std::min(ink.width, (cx + 1) * cell); ++x) {
            pixels[c].push_back(pixel_index(x, y, ink.width));
          }
        }
      }
    }
  }
  for (std::size_t c = 0; c < pixels.size(); ++c) {
    if (pixels[c].empty()) {
      continue;
    }
    const auto& coarse_box = holes.components[c].box;
    const PixelBox box{coarse_box.x * cell, coarse_box.y * cell, coarse_box.width * cell, coarse_box.height * cell};
    auto shape = enclosed_shape(walls, pixels[c], box, (coarse_bridge + 1) * cell, pen, margin);
    if (!shape) {
      continue;
    }
    // A hole mostly bounded by shapes already found is one of theirs, or the space between shapes
    // that arrows join in a ring; only a hole with an outline of its own is a shape.
    int outline = 0;
    int taken = 0;
    for (int y = shape->box.y; y < shape->box.bottom(); ++y) {
      for (int x = shape->box.x; x < shape->box.right(); ++x) {
        if (ink.bits[pixel_index(x, y, ink.width)] == 0 || shape->distance(x, y) > reach) {
          continue;
        }
        ++outline;
        taken += std::ranges::any_of(shapes, [&](const Shape& other) { return other.distance(x, y) <= reach; }) ? 1 : 0;
      }
    }
    if (outline > 0 && taken <= settings.max_shared_outline * outline) {
      shapes.push_back(std::move(*shape));
    }
  }
  std::ranges::sort(shapes, [](const Shape& a, const Shape& b) { return a.area > b.area; });
  return shapes;
}

/** The smallest shape holding more than half of the pixels, other than `self` and anything no bigger than it. */
std::optional<std::size_t> container_of(const std::vector<Shape>& shapes, const std::vector<std::size_t>& pixels,
                                        int page_width, std::optional<std::size_t> self) {
  std::optional<std::size_t> best;
  for (std::size_t s = 0; s < shapes.size(); ++s) {
    if (self && (s == *self || shapes[s].area <= shapes[*self].area)) {
      continue;
    }
    std::size_t in = 0;
    for (const auto i : pixels) {
      const int x = static_cast<int>(i % static_cast<std::size_t>(page_width));
      const int y = static_cast<int>(i / static_cast<std::size_t>(page_width));
      in += shapes[s].contains(x, y) ? 1 : 0;
    }
    if (2 * in > pixels.size() && (!best || shapes[s].area < shapes[*best].area)) {
      best = s;
    }
  }
  return best;
}

struct Unions {
  std::vector<std::size_t> parent;

  explicit Unions(std::size_t size) : parent(size) { std::iota(parent.begin(), parent.end(), std::size_t{0}); }
  std::size_t root(std::size_t i) {
    while (parent[i] != i) {
      parent[i] = parent[parent[i]];
      i = parent[i];
    }
    return i;
  }
  void join(std::size_t into, std::size_t from) { parent[root(from)] = root(into); }
};

/** A piece of ink: a shape's outline, or a connected fragment of the rest. */
struct Unit {
  std::vector<std::size_t> pixels;
  PixelBox box;
  std::optional<std::size_t> container;
};

PixelBox box_of_pixels(const std::vector<std::size_t>& pixels, int page_width) {
  PixelBox box;
  for (const auto i : pixels) {
    const int x = static_cast<int>(i % static_cast<std::size_t>(page_width));
    const int y = static_cast<int>(i / static_cast<std::size_t>(page_width));
    box = enclosing(box, {x, y, 1, 1});
  }
  return box;
}

/** The two ends of a long piece: its pixels furthest along its box's longer side, one way and the other. */
std::array<std::pair<double, double>, 2> ends_of(const Unit& unit, int page_width) {
  const auto w = static_cast<std::size_t>(page_width);
  const bool wide = unit.box.width >= unit.box.height;
  std::size_t first = unit.pixels.front();
  std::size_t last = first;
  const auto along = [&](std::size_t i) { return wide ? i % w : i / w; };
  for (const auto i : unit.pixels) {
    first = along(i) < along(first) ? i : first;
    last = along(i) > along(last) ? i : last;
  }
  const auto point = [&](std::size_t i) { return std::pair{static_cast<double>(i % w), static_cast<double>(i / w)}; };
  return {point(first), point(last)};
}

/** Whether any pixel of the piece comes within `reach` of the point. */
bool near_point(const Unit& unit, std::pair<double, double> point, double reach, int page_width) {
  const auto w = static_cast<std::size_t>(page_width);
  return std::ranges::any_of(unit.pixels, [&](std::size_t i) {
    const double dx = static_cast<double>(i % w) - point.first;
    const double dy = static_cast<double>(i / w) - point.second;
    return dx * dx + dy * dy <= reach * reach;
  });
}

}  // namespace

std::vector<Drawing> split_drawings(const RegionDiff& settings, const Mask& new_ink, const Mask& walls,
                                    const Mask* old_ink, std::span<const Region> known) {
  const int width = new_ink.width;
  const int height = new_ink.height;
  const auto tracing = settings.tracer.trace({.width = width, .height = height, .bits = new_ink.bits});
  const double pen = std::max(2.0, tracing.stroke_width);
  const double reach = settings.outline_widths * pen + 1;
  const double crumb_reach = settings.crumb_widths * pen;
  const int margin = static_cast<int>(std::ceil(std::max(reach, crumb_reach))) + 2;
  auto candidates = shapes_in(settings, new_ink, walls, tracing, margin);

  // A shape's outline is the ink near its centre line; an outline pixel two shapes share goes to the
  // bigger, and a shape left with no ink of its own is dropped.
  std::vector<std::int32_t> owner(new_ink.bits.size(), -1);
  std::vector<Shape> shapes;
  std::vector<Unit> units;
  for (auto& shape : candidates) {
    Unit outline;
    const auto& box = shape.box;
    for (int y = box.y; y < box.bottom(); ++y) {
      for (int x = box.x; x < box.right(); ++x) {
        const auto i = pixel_index(x, y, width);
        if (new_ink.bits[i] != 0 && owner[i] < 0 && shape.distance(x, y) <= reach) {
          owner[i] = static_cast<std::int32_t>(shapes.size());
          outline.pixels.push_back(i);
        }
      }
    }
    if (!outline.pixels.empty()) {
      shapes.push_back(std::move(shape));
      units.push_back(std::move(outline));
    }
  }
  // The rest falls into connected fragments.
  Mask rest{width, height, image::Bytes(new_ink.bits.size(), 0)};
  for (std::size_t i = 0; i < rest.bits.size(); ++i) {
    rest.bits[i] = new_ink.bits[i] != 0 && owner[i] < 0 ? 1 : 0;
  }
  const auto fragments = image::label_components(rest);
  const std::size_t first_fragment = units.size();
  units.resize(first_fragment + fragments.components.size());
  for (std::size_t i = 0; i < fragments.labels.size(); ++i) {
    if (fragments.labels[i] > 0) {
      const auto unit = first_fragment + static_cast<std::size_t>(fragments.labels[i] - 1);
      owner[i] = static_cast<std::int32_t>(unit);
      units[unit].pixels.push_back(i);
    }
  }
  for (std::size_t u = 0; u < units.size(); ++u) {
    units[u].box = box_of_pixels(units[u].pixels, width);
    units[u].container = container_of(shapes, units[u].pixels, width,
                                      u < first_fragment ? std::optional<std::size_t>(u) : std::nullopt);
  }
  const auto is_shape = [&](std::size_t u) { return u < first_fragment; };

  Unions unions(units.size());
  // Groups of units, as they stand after each joining step.
  struct Group {
    Unit unit;
    std::size_t root = 0;
    bool shape = false;
  };
  const auto groups_now = [&] {
    std::map<std::size_t, Group> by_root;
    for (std::size_t u = 0; u < units.size(); ++u) {
      auto& group = by_root[unions.root(u)];
      group.root = unions.root(u);
      group.shape = group.shape || is_shape(u);
      group.unit.pixels.insert(group.unit.pixels.end(), units[u].pixels.begin(), units[u].pixels.end());
      group.unit.box = enclosing(group.unit.box, units[u].box);
      if (is_shape(u) || group.unit.pixels.size() == units[u].pixels.size()) {
        group.unit.container = units[u].container;
      }
    }
    std::vector<Group> groups;
    for (auto& [root, group] : by_root) {
      groups.push_back(std::move(group));
    }
    return groups;
  };
  const auto longest_side = [](const PixelBox& box) { return std::max(box.width, box.height); };
  const auto letter = [&](const Group& g) { return !g.shape && longest_side(g.unit.box) <= settings.max_letter_pixels; };

  // A crumb of a shape's own stroke left beside its outline (a wobble, an overshoot, a side gone
  // over twice) joins the shape. Outside the shape most of it must lie near the outline; inside,
  // where writing may come close to the outline, all of it. Once barbs have found their shafts, a
  // speck no bigger than that distance across, beside a broken side, joins too.
  const auto join_crumbs = [&](bool specks) {
    for (const auto& crumb : groups_now()) {
      if (crumb.shape) {
        continue;
      }
      const bool speck = specks && longest_side(crumb.unit.box) <= 2 * crumb_reach;
      for (std::size_t s = 0; s < shapes.size(); ++s) {
        const auto near = static_cast<std::size_t>(std::ranges::count_if(crumb.unit.pixels, [&](std::size_t i) {
          return shapes[s].distance(static_cast<int>(i % static_cast<std::size_t>(width)),
                                    static_cast<int>(i / static_cast<std::size_t>(width))) <= crumb_reach;
        }));
        const bool inside = crumb.unit.container == s;
        if (near == crumb.unit.pixels.size() || (speck && near > 0) ||
            (!inside && static_cast<double>(near) >= settings.min_crumb_fraction * crumb.unit.pixels.size())) {
          unions.join(s, crumb.root);
          break;
        }
      }
    }
  };
  join_crumbs(false);
  std::vector<bool> shape_root(units.size(), false);
  for (std::size_t u = 0; u < first_fragment; ++u) {
    shape_root[unions.root(u)] = true;
  }
  // A stroke the tracer followed across fragments, such as a broken shaft it bridged, joins them,
  // unless a shape's outline (or a crumb of it) lies between them.
  for (const auto& stroke : tracing.strokes) {
    std::optional<std::size_t> first;
    for (const auto& point : stroke.points) {
      const int px = static_cast<int>(std::lround(point.x));
      const int py = static_cast<int>(std::lround(point.y));
      std::optional<std::size_t> here;
      for (int dy = -1; dy <= 1 && !here; ++dy) {
        for (int dx = -1; dx <= 1 && !here; ++dx) {
          const int x = px + dx;
          const int y = py + dy;
          if (x >= 0 && y >= 0 && x < width && y < height) {
            const auto o = owner[pixel_index(x, y, width)];
            if (o >= 0) {
              here = static_cast<std::size_t>(o);
            }
          }
        }
      }
      if (!here) {
        continue;
      }
      if (shape_root[unions.root(*here)]) {
        first.reset();
        continue;
      }
      if (first && units[*first].container == units[*here].container) {
        unions.join(*first, *here);
      }
      first = here;
    }
  }

  // An arrowhead's barbs apart from their shaft (drawn as a separate stroke, or cut off where its tip
  // lies on an outline) go to the shaft whose end they're at.
  {
    const auto groups = groups_now();
    std::vector<std::array<std::pair<double, double>, 2>> ends(groups.size());
    for (std::size_t g = 0; g < groups.size(); ++g) {
      ends[g] = ends_of(groups[g].unit, width);
    }
    for (const auto& barb : groups) {
      if (barb.shape || longest_side(barb.unit.box) > settings.max_barb_widths * pen) {
        continue;
      }
      for (std::size_t g = 0; g < groups.size(); ++g) {
        const auto& shaft = groups[g];
        if (shaft.shape || longest_side(shaft.unit.box) <= settings.max_letter_pixels ||
            shaft.unit.container != barb.unit.container) {
          continue;
        }
        const double reach_end = settings.barb_gap_widths * pen;
        if (near_point(barb.unit, ends[g][0], reach_end, width) || near_point(barb.unit, ends[g][1], reach_end, width)) {
          unions.join(shaft.root, barb.root);
          break;
        }
      }
    }
  }
  join_crumbs(true);
  // Letters inside one shape are its label, a ring with its digit, so they are one group; elsewhere
  // letters group into words when their boxes come close.
  {
    const auto groups = groups_now();
    for (std::size_t i = 0; i < groups.size(); ++i) {
      for (std::size_t j = i + 1; j < groups.size(); ++j) {
        const auto& a = groups[i];
        const auto& b = groups[j];
        if (!letter(a) || !letter(b) || a.unit.container != b.unit.container) {
          continue;
        }
        if (a.unit.container || gap(a.unit.box, b.unit.box) <= settings.merge_gap_pixels) {
          unions.join(a.root, b.root);
        }
      }
    }
  }

  const auto groups = groups_now();
  // Old closed shapes may enclose new ink: a label written into a shape drawn in an earlier frame.
  // Only worth finding when some new ink lies in no new shape and there are known regions to name.
  std::vector<Shape> old_shapes;
  const bool loose = std::ranges::any_of(groups, [](const Group& g) { return !g.unit.container.has_value(); });
  if (loose && !known.empty() && old_ink != nullptr && old_ink->width == width && old_ink->height == height) {
    const auto old_tracing = settings.tracer.trace({.width = width, .height = height, .bits = old_ink->bits});
    old_shapes = shapes_in(settings, *old_ink, *old_ink, old_tracing, margin);
  }
  std::map<std::size_t, std::size_t> index_of_root;
  for (std::size_t g = 0; g < groups.size(); ++g) {
    index_of_root[groups[g].root] = g;
  }
  std::vector<Drawing> drawings;
  drawings.reserve(groups.size());
  for (const auto& group : groups) {
    const auto& box = group.unit.box;
    Drawing drawing{.box = box,
                    .ink = {box.width, box.height,
                            image::Bytes(static_cast<std::size_t>(box.width) * static_cast<std::size_t>(box.height), 0)},
                    .pixel_count = static_cast<int>(group.unit.pixels.size()),
                    .inside_drawing = std::nullopt,
                    .inside_known = std::nullopt};
    for (const auto i : group.unit.pixels) {
      const int x = static_cast<int>(i % static_cast<std::size_t>(width));
      const int y = static_cast<int>(i / static_cast<std::size_t>(width));
      drawing.ink.bits[pixel_index(x - box.x, y - box.y, box.width)] = 1;
    }
    if (group.unit.container) {
      drawing.inside_drawing = index_of_root.at(unions.root(*group.unit.container));
    } else if (const auto old = container_of(old_shapes, group.unit.pixels, width, std::nullopt)) {
      const auto& line = old_shapes[*old].line_box;
      const auto best = std::ranges::max_element(
          known, [&](const Region& a, const Region& b) { return iou(a.box, line) < iou(b.box, line); });
      if (best != known.end() && iou(best->box, line) >= settings.min_known_shape_overlap) {
        drawing.inside_known = best->number;
      }
    }
    drawings.push_back(std::move(drawing));
  }
  return drawings;
}

}  // namespace inkcast::ink
