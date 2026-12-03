#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <vector>

#include "raster.hpp"
#include "sketch/sketch.hpp"

namespace inkcast::sketch {

namespace {

using raster::Grid;
using raster::Pixel;

/** Where the main stroke's pixels sit in the bitmap. */
struct Bounds {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;

  [[nodiscard]] int width() const { return right - left + 1; }
  [[nodiscard]] int height() const { return bottom - top + 1; }
};

Bounds bounds_of(std::span<const Pixel> pixels) {
  Bounds box{pixels[0].x, pixels[0].y, pixels[0].x, pixels[0].y};
  for (const auto& pixel : pixels) {
    box.left = std::min(box.left, pixel.x);
    box.top = std::min(box.top, pixel.y);
    box.right = std::max(box.right, pixel.x);
    box.bottom = std::max(box.bottom, pixel.y);
  }
  return box;
}

/** The pixels drawn into a grid with `margin` empty pixels around `box`. */
Grid grid_of(std::span<const Pixel> pixels, const Bounds& box, int margin) {
  Grid grid(box.width() + 2 * margin, box.height() + 2 * margin);
  for (const auto& pixel : pixels) {
    grid.set(pixel.x - box.left + margin, pixel.y - box.top + margin);
  }
  return grid;
}

// Closed shapes ---------------------------------------------------------------------------------

constexpr std::array<Kind, 3> closed_kinds{Kind::rectangle, Kind::ellipse, Kind::diamond};

/** How far a point is out from the centre of a unit shape of the kind: 1 on its outline. */
double reach(Kind kind, double x, double y) {
  switch (kind) {
    case Kind::ellipse: return std::sqrt(x * x + y * y);
    case Kind::diamond: return std::abs(x) + std::abs(y);
    default: return std::max(std::abs(x), std::abs(y));
  }
}

/** The area of the kind's shape with half-axes a and b. */
double area(Kind kind, double a, double b) {
  switch (kind) {
    case Kind::ellipse: return std::numbers::pi * a * b;
    case Kind::diamond: return 2 * a * b;
    default: return 4 * a * b;
  }
}

/** A shape of one kind laid over the inside of the ink: turned by `angle`, centred on (u, v) in turned axes. */
struct ShapeFit {
  Kind kind = Kind::unknown;
  double overlap = 0;
  double angle = 0;
  double u = 0;
  double v = 0;
  double a = 0;
  double b = 0;

  /** The point's reach in this shape, after growing (or, negative, shrinking) both half-axes by `by`. */
  [[nodiscard]] double reach_of(const Pixel& pixel, double by) const {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    const double pu = pixel.x * c + pixel.y * s - u;
    const double pv = -pixel.x * s + pixel.y * c - v;
    return reach(kind, pu / std::max(1.0, a + by), pv / std::max(1.0, b + by));
  }
};

/**
 * For each kind, the turn within `max_tilt_degrees` at which the kind's shape, fitted to the bounding box
 * of the inside, overlaps the inside best.
 */
std::array<ShapeFit, 3> fit_shapes(std::span<const Pixel> inside, double max_tilt_degrees) {
  std::array<ShapeFit, 3> best;
  for (std::size_t k = 0; k < closed_kinds.size(); ++k) {
    best[k].kind = closed_kinds[k];
  }
  // The turned box comes from the hull alone, and large insides are sampled: five thousand pixels
  // measure the overlap well enough.
  const auto hull = raster::convex_hull({inside.begin(), inside.end()});
  const std::size_t stride = std::max<std::size_t>(1, inside.size() / 5000);
  const double sampled = static_cast<double>((inside.size() + stride - 1) / stride) * static_cast<double>(stride);
  const int steps = static_cast<int>(max_tilt_degrees);
  for (int degrees = -steps; degrees <= steps; ++degrees) {
    const double angle = degrees * std::numbers::pi / 180;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    double min_u = 1e18;
    double max_u = -1e18;
    double min_v = 1e18;
    double max_v = -1e18;
    for (const auto& pixel : hull) {
      const double pu = pixel.x * c + pixel.y * s;
      const double pv = -pixel.x * s + pixel.y * c;
      min_u = std::min(min_u, pu);
      max_u = std::max(max_u, pu);
      min_v = std::min(min_v, pv);
      max_v = std::max(max_v, pv);
    }
    const double u = (min_u + max_u) / 2;
    const double v = (min_v + max_v) / 2;
    const double a = (max_u - min_u) / 2 + 0.5;
    const double b = (max_v - min_v) / 2 + 0.5;
    for (auto& fit : best) {
      int within = 0;
      for (std::size_t i = 0; i < inside.size(); i += stride) {
        const double pu = inside[i].x * c + inside[i].y * s - u;
        const double pv = -inside[i].x * s + inside[i].y * c - v;
        within += reach(fit.kind, pu / a, pv / b) <= 1 ? 1 : 0;
      }
      const double common = within * (static_cast<double>(inside.size()) / sampled) * static_cast<double>(stride);
      const double overlap = common / (static_cast<double>(inside.size()) + area(fit.kind, a, b) - common);
      if (overlap > fit.overlap) {
        fit = {fit.kind, overlap, angle, u, v, a, b};
      }
    }
  }
  return best;
}

/** How much of the four corners of the rectangle's box, each 0.3 of its sides, the inside fills. */
double corner_fill(std::span<const Pixel> inside, const ShapeFit& rectangle) {
  const double c = std::cos(rectangle.angle);
  const double s = std::sin(rectangle.angle);
  int filled = 0;
  for (const auto& pixel : inside) {
    const double pu = pixel.x * c + pixel.y * s - rectangle.u;
    const double pv = -pixel.x * s + pixel.y * c - rectangle.v;
    filled += std::abs(pu) >= 0.7 * rectangle.a && std::abs(pv) >= 0.7 * rectangle.b ? 1 : 0;
  }
  return filled / (4 * 0.3 * rectangle.a * 0.3 * rectangle.b);
}

/** The kind of a closed stroke around `inside`, the largest hole it encloses. */
Recognition closed_shape(const Recogniser& settings, std::span<const Pixel> ink, std::span<const Pixel> inside,
                         double width) {
  const auto fits = fit_shapes(inside, settings.max_tilt_degrees);
  const ShapeFit& rectangle = fits[0];
  const ShapeFit& ellipse = fits[1];
  const ShapeFit& diamond = fits[2];
  // A rectangle fills the corners of its box and an ellipse leaves them empty, whatever the wobble
  // along the sides; a rounded square in between is neither.
  const double corners = corner_fill(inside, rectangle);
  const ShapeFit* chosen = nullptr;
  if (diamond.overlap >= settings.min_shape_fit &&
      diamond.overlap - std::max(rectangle.overlap, ellipse.overlap) >= settings.min_fit_margin) {
    chosen = &diamond;
  } else if (rectangle.overlap >= settings.min_shape_fit && corners >= settings.min_corner_fill &&
             rectangle.overlap >= ellipse.overlap) {
    chosen = &rectangle;
  } else if (ellipse.overlap >= settings.min_shape_fit && corners <= settings.max_ellipse_corner_fill &&
             ellipse.overlap - std::max(rectangle.overlap, diamond.overlap) >= settings.min_fit_margin) {
    chosen = &ellipse;
  }
  if (chosen == nullptr) {
    return {};
  }
  const ShapeFit& best = *chosen;
  // The stroke runs just outside the fitted shape. Ink well inside it is writing or a divider, and
  // ink well outside it is something else drawn on; the margins allow for wobble and overshoot.
  const double smaller = std::min(best.a, best.b);
  const double inner_margin = 2 * width + 0.06 * smaller;
  const double outer_margin = 3 * width + 0.1 * smaller;
  int within = 0;
  int beyond = 0;
  for (const auto& pixel : ink) {
    within += best.reach_of(pixel, -inner_margin) < 1 ? 1 : 0;
    beyond += best.reach_of(pixel, outer_margin) > 1 ? 1 : 0;
  }
  const double count = static_cast<double>(ink.size());
  if (within > 2 * width * width + 0.005 * count || beyond > 2 * width * width + 0.03 * count) {
    return {};
  }
  return {.kind = best.kind, .start = {}, .end = {}, .head_at_start = false, .head_at_end = false, .fit = best.overlap};
}

// Lines and arrows ------------------------------------------------------------------------------

/** A pixel's place relative to an end of the stroke: `back` along the stroke from the end, `off` to one side. */
struct Offset {
  double back = 0;
  double off = 0;
};

enum class EndShape { plain, head, unclear };

/**
 * Whether the ink off the shaft at one end is an arrowhead: a barb on each side, each a short
 * straight stroke from the end swept back from the shaft, both about the same size.
 */
EndShape end_shape(std::span<const Offset> stray, double width, double length) {
  if (static_cast<double>(stray.size()) <= 2 * width) {
    return EndShape::plain;
  }
  std::array<double, 2> spans{};
  for (const double side : {1.0, -1.0}) {
    std::vector<Offset> barb;
    for (const auto& offset : stray) {
      if (offset.off * side > 0) {
        barb.push_back({offset.back, offset.off * side});
      }
    }
    if (static_cast<double>(barb.size()) < std::max(2 * width, width * width / 4)) {
      return EndShape::unclear;
    }
    const Offset tip = *std::ranges::max_element(barb, {}, &Offset::off);
    if (tip.off > 0.5 * length || tip.back < 0.25 * tip.off || tip.back > 4 * tip.off) {
      return EndShape::unclear;
    }
    // Most of the barb lies along the segment from the end to its tip.
    const double tip_length = std::hypot(tip.back, tip.off);
    const double tolerance = 1.5 * width + 0.15 * tip.off;
    const auto along = std::ranges::count_if(barb, [&](const Offset& p) {
      const double t = std::clamp((p.back * tip.back + p.off * tip.off) / (tip_length * tip_length), 0.0, 1.0);
      return std::hypot(p.back - t * tip.back, p.off - t * tip.off) <= tolerance;
    });
    if (static_cast<double>(along) < 0.8 * static_cast<double>(barb.size())) {
      return EndShape::unclear;
    }
    spans[side > 0 ? 0 : 1] = tip.off;
  }
  return std::min(spans[0], spans[1]) >= 0.35 * std::max(spans[0], spans[1]) ? EndShape::head : EndShape::unclear;
}

/** The ink as one straight stroke, with or without arrowheads, between its two furthest-apart pixels. */
Recognition open_stroke(const Recogniser& settings, std::span<const Pixel> ink, double width) {
  // The two furthest-apart pixels are the stroke's ends: for an arrow, the tail and the tip.
  const auto hull = raster::convex_hull({ink.begin(), ink.end()});
  Pixel first = hull[0];
  Pixel second = hull[0];
  double furthest = 0;
  for (std::size_t i = 0; i < hull.size(); ++i) {
    for (std::size_t j = i + 1; j < hull.size(); ++j) {
      const double d = std::hypot(hull[j].x - hull[i].x, hull[j].y - hull[i].y);
      if (d > furthest) {
        furthest = d;
        first = hull[i];
        second = hull[j];
      }
    }
  }
  const double length = furthest;
  if (length < std::max(static_cast<double>(settings.min_size), 6 * width)) {
    return {};
  }
  const double ux = (second.x - first.x) / length;
  const double uy = (second.y - first.y) / length;
  std::vector<Offset> along;  // `back` from the first end, `off` across
  along.reserve(ink.size());
  for (const auto& pixel : ink) {
    const double dx = pixel.x - first.x;
    const double dy = pixel.y - first.y;
    along.push_back({dx * ux + dy * uy, dx * -uy + dy * ux});
  }
  // Both ends lie on the shaft, so the shaft runs between them. Away from the ends, where any heads
  // are, the stroke must stay near it: a curve or a zigzag strays.
  std::vector<double> middle;
  for (const auto& p : along) {
    if (p.back >= 0.3 * length && p.back <= 0.7 * length) {
      middle.push_back(std::abs(p.off));
    }
  }
  if (middle.empty()) {
    return {};
  }
  const auto rank = middle.begin() + static_cast<std::ptrdiff_t>(static_cast<double>(middle.size() - 1) * 0.95);
  std::ranges::nth_element(middle, rank);
  const double spread = *rank;
  if (spread - width / 2 > settings.max_bend * length + 1) {
    return {};
  }
  // Ink off the shaft must be arrowheads at the ends. Near an end the shaft runs almost straight
  // into it, so ink there that sets off at more than about 12 degrees from the shaft is a barb.
  const double band = spread + width;
  std::vector<Offset> at_first;
  std::vector<Offset> at_second;
  int in_middle = 0;
  const auto barb = [&](double back, double off) {
    return back <= 0.45 * length && std::hypot(back, off) >= 1.5 * width && std::abs(off) > width &&
           std::abs(off) > 0.21 * back;
  };
  for (const auto& p : along) {
    if (std::abs(p.off) > band && p.back > 0.4 * length && p.back < 0.6 * length) {
      ++in_middle;
    }
    if (barb(p.back, p.off)) {
      at_first.push_back({p.back, p.off});
    }
    if (barb(length - p.back, -p.off)) {
      at_second.push_back({length - p.back, -p.off});
    }
  }
  const EndShape start = end_shape(at_first, width, length);
  const EndShape end = end_shape(at_second, width, length);
  if (in_middle > width * width || start == EndShape::unclear || end == EndShape::unclear) {
    return {};
  }
  const bool arrow = start == EndShape::head || end == EndShape::head;
  return {.kind = arrow ? Kind::arrow : Kind::line,
          .start = {static_cast<double>(first.x), static_cast<double>(first.y)},
          .end = {static_cast<double>(second.x), static_cast<double>(second.y)},
          .head_at_start = start == EndShape::head,
          .head_at_end = end == EndShape::head,
          .fit = std::clamp(1 - (spread - width / 2) / length, 0.0, 1.0)};
}

/** The bitmap's pixels in the stroke's cells, read as an open stroke. */
Recognition open_stroke_of(const Recogniser& settings, std::span<const Pixel> stroke, const Bitmap& ink, int scale) {
  const Bounds box = bounds_of(stroke);
  Grid chosen(box.right + 1, box.bottom + 1);
  for (const auto& cell : stroke) {
    chosen.set(cell.x, cell.y);
  }
  std::vector<Pixel> pixels;
  for (int y = 0; y < ink.height; ++y) {
    for (int x = 0; x < ink.width; ++x) {
      if (ink.bits[static_cast<std::size_t>(y) * static_cast<std::size_t>(ink.width) + static_cast<std::size_t>(x)] != 0 &&
          chosen.at(x / scale, y / scale)) {
        pixels.push_back({x, y});
      }
    }
  }
  Recogniser unscaled = settings;
  unscaled.min_size = settings.min_size * scale;
  return open_stroke(unscaled, pixels, raster::stroke_width(grid_of(pixels, bounds_of(pixels), 1)));
}

/**
 * What the ink is, from `all`, its non-empty set of cells, each `scale` pixels square; `settings`
 * are in cells. An open stroke is read from the bitmap's own pixels, so small arrowheads count.
 */
Recognition recognise_cells(const Recogniser& settings, std::span<const Pixel> all, const Bitmap& ink, int scale) {
  // Strokes that don't quite meet, at a corner or where a closed shape doesn't close, are joined
  // by thickening the ink enough to bridge gaps up to `max_gap` of its mean side.
  const Bounds all_box = bounds_of(all);
  const double width = raster::stroke_width(grid_of(all, all_box, 1));
  const double gap = std::max(1.5 * width, settings.max_gap * (all_box.width() + all_box.height()) / 2);
  const int radius = static_cast<int>(std::ceil(gap / 2));
  const int margin = radius + 2;
  const Grid drawn = grid_of(all, all_box, margin);
  const Grid thick = raster::dilate(drawn, radius);
  // One drawing, give or take specks: a second piece of real ink is writing or another drawing.
  const auto pieces = raster::blobs(thick, 1, true);
  std::vector<Pixel> stroke;
  for (const auto& p : pieces[0].pixels) {
    if (drawn.at(p.x, p.y)) {
      stroke.push_back({p.x + all_box.left - margin, p.y + all_box.top - margin});
    }
  }
  for (std::size_t i = 1; i < pieces.size(); ++i) {
    const auto inked = std::ranges::count_if(pieces[i].pixels, [&drawn](const Pixel& p) { return drawn.at(p.x, p.y); });
    if (static_cast<double>(inked) >= std::max(12.0, 2 * width * width)) {
      return {};
    }
  }
  const Bounds box = bounds_of(stroke);
  if (std::max(box.width(), box.height()) < settings.min_size || std::max(box.width(), box.height()) < 4 * width) {
    return {};
  }
  // A closed stroke, thickened, encloses a hole: the shape's inside, shrunk by the thickening.
  const auto paper = raster::blobs(thick, 0, false);
  std::vector<const raster::Blob*> enclosed;
  Grid outside(drawn.width, drawn.height);
  for (const auto& blob : paper) {
    if (!blob.touches_edge) {
      enclosed.push_back(&blob);
    } else {
      for (const auto& p : blob.pixels) {
        outside.set(p.x, p.y);
      }
    }
  }
  if (enclosed.empty()) {
    return open_stroke_of(settings, stroke, ink, scale);
  }
  // A second sizeable hole is a divided shape, a figure eight or writing.
  if (enclosed.size() > 1 && enclosed[1]->pixels.size() * 10 >= enclosed[0]->pixels.size()) {
    return {};
  }
  // The hole grown back over the paper up to the ink is the inside. The paper around the shape,
  // out to the ink, is a wall too, so the inside doesn't leak out through a gap.
  Grid walls = raster::dilate(outside, radius);
  for (std::size_t i = 0; i < walls.bits.size(); ++i) {
    walls.bits[i] = walls.bits[i] != 0 || drawn.bits[i] != 0 ? 1 : 0;
  }
  std::vector<Pixel> inside = raster::grow_within(enclosed[0]->pixels, walls, 2 * radius + 2);
  const double box_area = static_cast<double>(box.width()) * static_cast<double>(box.height());
  if (static_cast<double>(inside.size()) < 0.2 * box_area) {
    return open_stroke_of(settings, stroke, ink, scale);
  }
  for (auto& pixel : inside) {
    pixel = {pixel.x + all_box.left - margin, pixel.y + all_box.top - margin};
  }
  return closed_shape(settings, stroke, inside, width);
}

}  // namespace

Recognition Recogniser::recognise(const Bitmap& ink) const {
  if (ink.width <= 0 || ink.height <= 0 ||
      ink.bits.size() < static_cast<std::size_t>(ink.width) * static_cast<std::size_t>(ink.height)) {
    return {};
  }
  // A large bitmap is read at a coarser scale, a cell inked when any of its pixels is: shapes
  // keep their form and strokes stay joined, and the work stays a few milliseconds.
  const int scale = std::max(1, (std::max(ink.width, ink.height) + max_working_size - 1) / max_working_size);
  const int columns = (ink.width + scale - 1) / scale;
  const int rows = (ink.height + scale - 1) / scale;
  Grid cells(columns, rows);
  for (int y = 0; y < ink.height; ++y) {
    for (int x = 0; x < ink.width; ++x) {
      if (ink.bits[static_cast<std::size_t>(y) * static_cast<std::size_t>(ink.width) + static_cast<std::size_t>(x)] != 0) {
        cells.set(x / scale, y / scale);
      }
    }
  }
  std::vector<Pixel> all;
  for (int y = 0; y < rows; ++y) {
    for (int x = 0; x < columns; ++x) {
      if (cells.at(x, y)) {
        all.push_back({x, y});
      }
    }
  }
  if (all.empty()) {
    return {};
  }
  Recogniser scaled = *this;
  scaled.min_size = (min_size + scale - 1) / scale;
  return recognise_cells(scaled, all, ink, scale);
}

std::string_view name(Kind kind) {
  switch (kind) {
    case Kind::rectangle: return "rectangle";
    case Kind::ellipse: return "ellipse";
    case Kind::diamond: return "diamond";
    case Kind::line: return "line";
    case Kind::arrow: return "arrow";
    case Kind::unknown: break;
  }
  return "unknown";
}

}  // namespace inkcast::sketch
