#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <ranges>
#include <utility>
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

constexpr std::array<Kind, 7> closed_kinds{Kind::rectangle, Kind::ellipse,  Kind::diamond, Kind::triangle,
                                           Kind::pentagon,  Kind::hexagon, Kind::star};
constexpr std::size_t first_polygon = 3;

/** The turn through which the kind's shape looks the same, in degrees; 0 for the kinds that stay upright. */
double period_of(Kind kind) {
  switch (kind) {
    case Kind::triangle: return 360;
    case Kind::pentagon:
    case Kind::star: return 72;
    case Kind::hexagon: return 60;
    default: return 0;
  }
}

double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }

/**
 * How far (x, y) is out from the middle of the polygon, along the ray from the middle through it:
 * 1 on its outline. Every outline is star-shaped about the middle of its box, so the ray crosses once.
 */
double polygon_reach(std::span<const Point> corners, double x, double y) {
  if (x == 0 && y == 0) {
    return 0;
  }
  const Point ray{x, y};
  double reach = 0;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const Point from = corners[i];
    const Point side{corners[(i + 1) % corners.size()].x - from.x, corners[(i + 1) % corners.size()].y - from.y};
    const double denominator = cross(ray, side);
    if (denominator == 0) {
      continue;
    }
    const double t = cross(from, side) / denominator;  // where the ray meets the side, in multiples of (x, y)
    const double s = cross(from, ray) / denominator;   // and how far along the side
    if (t > 0 && s >= 0 && s <= 1) {
      reach = std::max(reach, 1 / t);
    }
  }
  return reach;
}

/** The area inside the polygon. */
double polygon_area(std::span<const Point> corners) {
  double twice = 0;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    twice += cross(corners[i], corners[(i + 1) % corners.size()]);
  }
  return std::abs(twice) / 2;
}

/**
 * A polygon kind's outline, ready to measure against: its area and, when it is convex, each side as
 * the line n.p = 1, so a point's reach is the largest n.p.
 */
struct Polygon {
  std::span<const Point> corners;
  double area = 0;
  std::vector<Point> sides;
};

Polygon polygon_of(Kind kind) {
  Polygon polygon{.corners = outline(kind), .area = polygon_area(outline(kind)), .sides = {}};
  if (kind == Kind::star) {
    return polygon;
  }
  for (std::size_t i = 0; i < polygon.corners.size(); ++i) {
    const Point from = polygon.corners[i];
    const Point to = polygon.corners[(i + 1) % polygon.corners.size()];
    const Point normal{to.y - from.y, from.x - to.x};
    const double offset = normal.x * from.x + normal.y * from.y;
    polygon.sides.push_back({normal.x / offset, normal.y / offset});
  }
  return polygon;
}

const Polygon& prepared(Kind kind) {
  static const std::array<Polygon, 4> polygons{polygon_of(Kind::triangle), polygon_of(Kind::pentagon),
                                               polygon_of(Kind::hexagon), polygon_of(Kind::star)};
  switch (kind) {
    case Kind::triangle: return polygons[0];
    case Kind::pentagon: return polygons[1];
    case Kind::hexagon: return polygons[2];
    default: return polygons[3];
  }
}

/** How far a point is out from the centre of a unit shape of the kind: 1 on its outline. */
double reach(Kind kind, double x, double y) {
  switch (kind) {
    case Kind::ellipse: return std::sqrt(x * x + y * y);
    case Kind::diamond: return std::abs(x) + std::abs(y);
    case Kind::rectangle: return std::max(std::abs(x), std::abs(y));
    default: break;
  }
  const Polygon& shape = prepared(kind);
  if (shape.sides.empty()) {
    return polygon_reach(shape.corners, x, y);
  }
  double furthest = 0;
  for (const auto& side : shape.sides) {
    furthest = std::max(furthest, side.x * x + side.y * y);
  }
  return furthest;
}

/** The area of the kind's shape with half-axes a and b. */
double area(Kind kind, double a, double b) {
  switch (kind) {
    case Kind::ellipse: return std::numbers::pi * a * b;
    case Kind::diamond: return 2 * a * b;
    case Kind::rectangle: return 4 * a * b;
    default: return prepared(kind).area * a * b;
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

  /** The point in the shape's turned axes, measured from its centre. */
  [[nodiscard]] Point local(const Pixel& pixel) const {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {pixel.x * c + pixel.y * s - u, -pixel.x * s + pixel.y * c - v};
  }
  /** The point's reach in this shape, after growing (or, negative, shrinking) both half-axes by `by`. */
  [[nodiscard]] double reach_of(const Pixel& pixel, double by) const {
    const Point p = local(pixel);
    return reach(kind, p.x / std::max(1.0, a + by), p.y / std::max(1.0, b + by));
  }
  /** A polygon kind's corners, in the same pixels as the inside. */
  [[nodiscard]] std::vector<Point> corners() const {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    std::vector<Point> placed;
    for (const auto& corner : outline(kind)) {
      const double pu = u + corner.x * a;
      const double pv = v + corner.y * b;
      placed.push_back({pu * c - pv * s, pu * s + pv * c});
    }
    return placed;
  }
};

/**
 * The shape of `kind` turned by `degrees` and fitted to the turned bounding box of the inside (from its
 * hull), with its overlap measured on about `samples` of the inside's pixels.
 */
ShapeFit fit_at(Kind kind, double degrees, std::span<const Pixel> inside, std::span<const Pixel> hull, std::size_t samples) {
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
  const std::size_t stride = std::max<std::size_t>(1, inside.size() / samples);
  const double sampled = static_cast<double>((inside.size() + stride - 1) / stride) * static_cast<double>(stride);
  int within = 0;
  for (std::size_t i = 0; i < inside.size(); i += stride) {
    const double pu = inside[i].x * c + inside[i].y * s - u;
    const double pv = -inside[i].x * s + inside[i].y * c - v;
    within += reach(kind, pu / a, pv / b) <= 1 ? 1 : 0;
  }
  const double common = within * (static_cast<double>(inside.size()) / sampled) * static_cast<double>(stride);
  const double overlap = common / (static_cast<double>(inside.size()) + area(kind, a, b) - common);
  return {kind, overlap, angle, u, v, a, b};
}


/** The turn within `period` at which the kind fits best, found every 3 degrees (4 over a whole turn) and then to the degree. */
ShapeFit fit_any_turn(Kind kind, double period, std::span<const Pixel> inside, std::span<const Pixel> hull) {
  double coarse = 0;
  double coarse_overlap = -1;
  const double step = period > 120 ? 4 : 3;
  for (double degrees = -period / 2; degrees < period / 2; degrees += step) {
    const ShapeFit fit = fit_at(kind, degrees, inside, hull, 800);
    if (fit.overlap > coarse_overlap) {
      coarse_overlap = fit.overlap;
      coarse = degrees;
    }
  }
  ShapeFit best{.kind = kind, .overlap = 0, .angle = 0, .u = 0, .v = 0, .a = 0, .b = 0};
  for (int turn = -2; turn <= 2; ++turn) {
    const ShapeFit fit = fit_at(kind, coarse + turn, inside, hull, 3000);
    if (fit.overlap > best.overlap) {
      best = fit;
    }
  }
  return best;
}

/**
 * For each kind, the turn at which the kind's shape, fitted to the bounding box of the inside (from
 * `hull`), overlaps the inside best: within `max_tilt_degrees` for rectangles, ellipses and diamonds,
 * and anywhere in its period for the others. Large insides are sampled: a few thousand pixels measure
 * the overlap well enough.
 */
std::array<ShapeFit, closed_kinds.size()> fit_shapes(std::span<const Pixel> inside, std::span<const Pixel> hull,
                                                     double max_tilt_degrees) {
  std::array<ShapeFit, closed_kinds.size()> fits;
  for (std::size_t k = 0; k < closed_kinds.size(); ++k) {
    const Kind kind = closed_kinds[k];
    const double period = period_of(kind);
    if (period != 0) {
      fits[k] = fit_any_turn(kind, period, inside, hull);
      continue;
    }
    fits[k].kind = kind;
    const int steps = static_cast<int>(max_tilt_degrees);
    for (int degrees = -steps; degrees <= steps; ++degrees) {
      const ShapeFit fit = fit_at(kind, degrees, inside, hull, 5000);
      if (fit.overlap > fits[k].overlap) {
        fits[k] = fit;
      }
    }
  }
  return fits;
}

/**
 * The best overlap of a rectangle, an ellipse or a diamond turned any way: stretched to its box, each
 * looks the same turned a quarter. A polygon must beat it too, so it can't win by turning further.
 */
double upright_kinds_any_turn(std::span<const Pixel> inside, std::span<const Pixel> hull) {
  double best = 0;
  for (std::size_t k = 0; k < first_polygon; ++k) {
    best = std::max(best, fit_any_turn(closed_kinds[k], 90, inside, hull).overlap);
  }
  return best;
}

/** How much of the four corners of the rectangle's box, each 0.3 of its sides, the inside fills. */
double corner_fill(std::span<const Pixel> inside, const ShapeFit& rectangle) {
  int filled = 0;
  for (const auto& pixel : inside) {
    const Point p = rectangle.local(pixel);
    filled += std::abs(p.x) >= 0.7 * rectangle.a && std::abs(p.y) >= 0.7 * rectangle.b ? 1 : 0;
  }
  return filled / (4 * 0.3 * rectangle.a * 0.3 * rectangle.b);
}

double segment_distance(Point p, Point a, Point b) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  const double squared = dx * dx + dy * dy;
  const double t = squared == 0 ? 0 : std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / squared, 0.0, 1.0);
  return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

/** How far the point is from the nearest side of the closed polygon. */
double outline_distance(Point p, std::span<const Point> corners) {
  double nearest = 1e18;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    nearest = std::min(nearest, segment_distance(p, corners[i], corners[(i + 1) % corners.size()]));
  }
  return nearest;
}

/** The angle in degrees, brought within half the period of upright. */
double within_period(double degrees, double period) {
  if (period == 0) {
    return degrees;
  }
  double turned = std::fmod(degrees, period);
  if (turned > period / 2) {
    turned -= period;
  } else if (turned <= -period / 2) {
    turned += period;
  }
  return turned;
}

/** Where a closed shape's inside came from: the paper inside its stroke, or the whole of a crossed stroke and all it encloses. */
enum class Inside { paper, filled };

/**
 * The kind of a closed stroke around `inside`, in cells of `scale` pixels: the largest hole it encloses
 * or, for a star drawn with crossing strokes, everything it encloses, its strokes too.
 */
Recognition closed_shape(const Recogniser& settings, std::span<const Pixel> ink, std::span<const Pixel> inside,
                         double width, int scale, Inside from) {
  const auto hull = raster::convex_hull({inside.begin(), inside.end()});
  const auto fits = fit_shapes(inside, hull, settings.max_tilt_degrees);
  const ShapeFit& rectangle = fits[0];
  const ShapeFit& ellipse = fits[1];
  const ShapeFit& diamond = fits[2];
  const ShapeFit& polygon = *std::max_element(fits.begin() + first_polygon, fits.end(),
                                              [](const ShapeFit& x, const ShapeFit& y) { return x.overlap < y.overlap; });
  double runner_up = 0;
  for (const auto& fit : fits) {
    if (fit.kind != polygon.kind) {
      runner_up = std::max(runner_up, fit.overlap);
    }
  }
  const double min_fit = polygon.kind == Kind::star ? settings.min_star_fit : settings.min_polygon_fit;
  const bool polygon_wins = polygon.overlap >= min_fit && polygon.overlap - runner_up >= settings.min_polygon_margin &&
                            polygon.overlap - upright_kinds_any_turn(inside, hull) >= settings.min_polygon_margin;
  // A rectangle fills the corners of its box and an ellipse leaves them empty, whatever the wobble
  // along the sides; a rounded square in between is neither.
  const double corners = corner_fill(inside, rectangle);
  const ShapeFit* chosen = nullptr;
  if (polygon_wins) {
    chosen = &polygon;
  } else if (diamond.overlap >= settings.min_shape_fit &&
             diamond.overlap - std::max(rectangle.overlap, ellipse.overlap) >= settings.min_fit_margin &&
             diamond.overlap >= polygon.overlap) {
    chosen = &diamond;
  } else if (rectangle.overlap >= settings.min_shape_fit && corners >= settings.min_corner_fill &&
             rectangle.overlap >= ellipse.overlap && rectangle.overlap >= polygon.overlap) {
    chosen = &rectangle;
  } else if (ellipse.overlap >= settings.min_shape_fit && corners <= settings.max_ellipse_corner_fill &&
             ellipse.overlap - std::max(rectangle.overlap, diamond.overlap) >= settings.min_fit_margin &&
             ellipse.overlap >= polygon.overlap) {
    chosen = &ellipse;
  }
  // Crossed strokes enclosing several holes are only ever a star.
  if (chosen == nullptr || (from == Inside::filled && chosen->kind != Kind::star)) {
    return {};
  }
  const ShapeFit& best = *chosen;
  // The stroke runs just outside the fitted shape. Ink well inside it is writing or a divider, and
  // ink well outside it is something else drawn on; the margins allow for wobble and overshoot. A
  // crossed star's own strokes run inside it.
  const double smaller = std::min(best.a, best.b);
  const double inner_margin = 2 * width + 0.06 * smaller;
  const double outer_margin = 3 * width + 0.1 * smaller;
  const bool polygonal = !outline(best.kind).empty();
  const auto outline_corners = polygonal ? best.corners() : std::vector<Point>{};
  int within = 0;
  int beyond = 0;
  for (const auto& pixel : ink) {
    if (polygonal) {
      const Point local = best.local(pixel);
      const bool in = reach(best.kind, local.x / best.a, local.y / best.b) < 1;
      const double off = outline_distance({static_cast<double>(pixel.x), static_cast<double>(pixel.y)}, outline_corners);
      within += in && off > inner_margin ? 1 : 0;
      beyond += !in && off > outer_margin ? 1 : 0;
    } else {
      within += best.reach_of(pixel, -inner_margin) < 1 ? 1 : 0;
      beyond += best.reach_of(pixel, outer_margin) > 1 ? 1 : 0;
    }
  }
  const double count = static_cast<double>(ink.size());
  if ((from == Inside::paper && within > 2 * width * width + 0.005 * count) || beyond > 2 * width * width + 0.03 * count) {
    return {};
  }
  // Back to the bitmap's pixels, the shape sized to the middle of its stroke.
  const double c = std::cos(best.angle);
  const double s = std::sin(best.angle);
  const double half_cell = (scale - 1) / 2.0;
  const double to_middle = from == Inside::paper ? width / 2 : -width / 2;
  return {.kind = best.kind,
          .start = {},
          .end = {},
          .head_at_start = false,
          .head_at_end = false,
          .path = {},
          .centre = {(best.u * c - best.v * s) * scale + half_cell, (best.u * s + best.v * c) * scale + half_cell},
          .width = 2 * (best.a + to_middle) * scale,
          .height = 2 * (best.b + to_middle) * scale,
          .rotation_degrees = within_period(best.angle * 180 / std::numbers::pi, period_of(best.kind)),
          .fit = best.overlap};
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
          .path = {},
          .centre = {},
          .width = 0,
          .height = 0,
          .rotation_degrees = 0,
          .fit = std::clamp(1 - (spread - width / 2) / length, 0.0, 1.0)};
}

// Curves and elbows -----------------------------------------------------------------------------

double distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

double length_of(std::span<const Point> path) {
  double length = 0;
  for (std::size_t i = 1; i < path.size(); ++i) {
    length += distance(path[i - 1], path[i]);
  }
  return length;
}

/** The point `along` pixels along the path from its start. */
Point at_length(std::span<const Point> path, double along) {
  for (std::size_t i = 1; i < path.size(); ++i) {
    const double step = distance(path[i - 1], path[i]);
    if (along <= step && step > 0) {
      const double t = along / step;
      return {path[i - 1].x + (path[i].x - path[i - 1].x) * t, path[i - 1].y + (path[i].y - path[i - 1].y) * t};
    }
    along -= step;
  }
  return path.back();
}

double path_distance(Point p, std::span<const Point> path) {
  double nearest = path.size() == 1 ? distance(p, path[0]) : 1e18;
  for (std::size_t i = 1; i < path.size(); ++i) {
    nearest = std::min(nearest, segment_distance(p, path[i - 1], path[i]));
  }
  return nearest;
}

/** The path's corners (Douglas-Peucker): the fewest of its points that keep every point within `tolerance`. */
std::vector<Point> simplified(std::span<const Point> path, double tolerance) {
  std::vector<bool> kept(path.size(), false);
  kept.front() = true;
  kept.back() = true;
  std::vector<std::pair<std::size_t, std::size_t>> spans{{0, path.size() - 1}};
  while (!spans.empty()) {
    const auto [first, last] = spans.back();
    spans.pop_back();
    std::size_t furthest = first;
    double furthest_distance = tolerance;
    for (std::size_t i = first + 1; i < last; ++i) {
      const double d = segment_distance(path[i], path[first], path[last]);
      if (d > furthest_distance) {
        furthest_distance = d;
        furthest = i;
      }
    }
    if (furthest != first) {
      kept[furthest] = true;
      spans.emplace_back(first, furthest);
      spans.emplace_back(furthest, last);
    }
  }
  std::vector<Point> corners;
  for (std::size_t i = 0; i < path.size(); ++i) {
    if (kept[i]) {
      corners.push_back(path[i]);
    }
  }
  return corners;
}

/** Whether the corners make an elbow: two to three legs, each along an axis and turning a right angle at each corner. */
bool elbow_legs(const Recogniser& settings, std::span<const Point> corners, double length, double width) {
  if (corners.size() < 3 || corners.size() > 4) {
    return false;
  }
  const double max_lean = std::tan(settings.max_elbow_lean_degrees * std::numbers::pi / 180);
  bool previous_across = false;
  for (std::size_t i = 1; i < corners.size(); ++i) {
    const double dx = std::abs(corners[i].x - corners[i - 1].x);
    const double dy = std::abs(corners[i].y - corners[i - 1].y);
    const bool across = dx >= dy;
    if (std::hypot(dx, dy) < std::max(3 * width, 0.05 * length) || std::min(dx, dy) > max_lean * std::max(dx, dy) ||
        (i > 1 && across == previous_across)) {
      return false;
    }
    previous_across = across;
  }
  return true;
}

/** How far the path strays from the circle through its ends and its middle, or -1 when there is no such circle. */
double off_circle(std::span<const Point> path, Point middle) {
  const Point a = path.front();
  const Point b = middle;
  const Point c = path.back();
  const double d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
  if (std::abs(d) < 1e-9) {
    return -1;
  }
  const double a2 = a.x * a.x + a.y * a.y;
  const double b2 = b.x * b.x + b.y * b.y;
  const double c2 = c.x * c.x + c.y * c.y;
  const Point centre{(a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d,
                     (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d};
  const double radius = distance(a, centre);
  double worst = 0;
  for (const auto& p : path) {
    worst = std::max(worst, std::abs(distance(p, centre) - radius));
  }
  return worst;
}

/**
 * The ink as one stroke that bends, with or without arrowheads: a curve or an elbow. Its centre line
 * is traced; ink off the line must be arrowheads at its ends.
 */
Recognition bent_stroke(const Recogniser& settings, std::span<const Pixel> ink, double width) {
  const Bounds box = bounds_of(ink);
  const Grid grid = grid_of(ink, box, 1);
  const Tracing tracing = Tracer{}.trace({.width = grid.width, .height = grid.height, .bits = grid.bits});
  if (tracing.strokes.empty() || tracing.strokes[0].closed || tracing.strokes[0].points.size() < 3) {
    return {};
  }
  std::vector<Point> path;
  for (const auto& p : tracing.strokes[0].points) {
    path.push_back({p.x + box.left - 1, p.y + box.top - 1});
  }
  // A barb the tracer carried on from the shaft, where the other one was too short to stay a
  // branch, is a hook back at an end: it is cut off, to be read as a barb. A blunt tip may leave a
  // second small hook behind the first.
  const double whole = length_of(path);
  const auto turn_at = [](Point before, Point corner, Point after) {
    const double in_x = corner.x - before.x;
    const double in_y = corner.y - before.y;
    const double out_x = after.x - corner.x;
    const double out_y = after.y - corner.y;
    return std::atan2(std::abs(in_x * out_y - in_y * out_x), in_x * out_x + in_y * out_y) * 180 / std::numbers::pi;
  };
  for (int cut = 0; cut < 4; ++cut) {
    const auto corners = simplified(path, width + 1);
    const std::size_t n = corners.size();
    if (n < 3) {
      break;
    }
    const auto index_of = [&path](Point corner) {
      return std::ranges::find_if(path, [&](const Point& p) { return p.x == corner.x && p.y == corner.y; });
    };
    if (turn_at(corners[n - 3], corners[n - 2], corners[n - 1]) > 100 && distance(corners[n - 2], corners[n - 1]) <= 0.3 * whole) {
      path.erase(index_of(corners[n - 2]) + 1, path.end());
    } else if (turn_at(corners[2], corners[1], corners[0]) > 100 && distance(corners[1], corners[0]) <= 0.3 * whole) {
      path.erase(path.begin(), index_of(corners[1]));
    } else {
      break;
    }
  }
  if (path.size() < 2) {
    return {};
  }
  // The centre line stops short of the ink's ends, and an arrow's tip is where its barbs start: each
  // end runs on as far as the ink does straight ahead.
  const auto run_on = [&](Point end, Point inward) {
    const double run = std::max(1e-9, distance(end, inward));
    const Point out{(end.x - inward.x) / run, (end.y - inward.y) / run};
    double ahead = 0;
    for (const auto& pixel : ink) {
      const double dx = pixel.x - end.x;
      const double dy = pixel.y - end.y;
      const double along = dx * out.x + dy * out.y;
      if (along > ahead && along <= 4 * width && std::abs(out.x * dy - out.y * dx) <= width / 2 + 1) {
        ahead = along;
      }
    }
    return Point{end.x + out.x * ahead, end.y + out.y * ahead};
  };
  {
    const double before = length_of(path);
    const Point last = run_on(path.back(), at_length(path, std::max(0.0, before - std::min(0.1 * before, 8 * width))));
    const Point first = run_on(path.front(), at_length(path, std::min(0.1 * before, 8 * width)));
    path.push_back(last);
    path.insert(path.begin(), first);
  }
  const double length = length_of(path);
  if (length < std::max(static_cast<double>(settings.min_size), 6 * width)) {
    return {};
  }
  // Ink off the centre line is sorted to the nearer end, where it may be a head; ink off it far from
  // both ends is something else.
  const double near = width + 1;
  const double head_reach = 0.45 * length;
  std::vector<Pixel> by_start;
  std::vector<Pixel> by_end;
  int in_middle = 0;
  for (const auto& pixel : ink) {
    const Point p{static_cast<double>(pixel.x), static_cast<double>(pixel.y)};
    if (path_distance(p, path) <= near) {
      continue;
    }
    const double to_start = distance(p, path.front());
    const double to_end = distance(p, path.back());
    if (std::min(to_start, to_end) > head_reach) {
      ++in_middle;
    } else {
      (to_start <= to_end ? by_start : by_end).push_back(pixel);
    }
  }
  if (in_middle > width * width) {
    return {};
  }
  // At each end the stroke runs in from a point a tenth of its length back; a barb is swept back from that.
  const auto shape_at = [&](Point end, Point inward, const std::vector<Pixel>& stray) {
    const double run = std::max(1e-9, distance(end, inward));
    const Point out{(end.x - inward.x) / run, (end.y - inward.y) / run};
    std::vector<Offset> offsets;
    for (const auto& pixel : stray) {
      const double dx = pixel.x - end.x;
      const double dy = pixel.y - end.y;
      const Offset offset{-(dx * out.x + dy * out.y), out.x * dy - out.y * dx};
      if (std::hypot(offset.back, offset.off) >= 1.5 * width) {
        offsets.push_back(offset);
      }
    }
    return end_shape(offsets, width, length);
  };
  const EndShape start = shape_at(path.front(), at_length(path, 0.1 * length), by_start);
  const EndShape end = shape_at(path.back(), at_length(path, 0.9 * length), by_end);
  if (start == EndShape::unclear || end == EndShape::unclear) {
    return {};
  }
  const bool headed = start == EndShape::head || end == EndShape::head;
  Recognition found{.kind = Kind::unknown,
                    .start = path.front(),
                    .end = path.back(),
                    .head_at_start = start == EndShape::head,
                    .head_at_end = end == EndShape::head,
                    .path = {},
                    .centre = {},
                    .width = 0,
                    .height = 0,
                    .rotation_degrees = 0,
                    .fit = 0};
  // An elbow: a few straight legs along the axes. The corners keep every point of the line within
  // the stroke's width and a little wobble.
  const auto corners = simplified(path, width + 0.03 * length + 1);
  if (elbow_legs(settings, corners, length, width)) {
    double worst = 0;
    for (const auto& p : path) {
      worst = std::max(worst, path_distance(p, corners));
    }
    found.kind = Kind::elbow;
    found.path = corners;
    found.fit = std::clamp(1 - worst / length, 0.0, 1.0);
    return found;
  }
  // A curve bends one way, as far as the arc its sagitta gives, and stays near the circle through its
  // ends and its middle.
  const double chord = distance(path.front(), path.back());
  if (chord < 2 * width) {
    return {};
  }
  const Point across{-(path.back().y - path.front().y) / chord, (path.back().x - path.front().x) / chord};
  double left = 0;
  double right = 0;
  for (const auto& p : path) {
    const double off = (p.x - path.front().x) * across.x + (p.y - path.front().y) * across.y;
    left = std::max(left, off);
    right = std::max(right, -off);
  }
  const double sagitta = std::max(left, right);
  const double bend_degrees = 4 * std::atan(2 * sagitta / chord) * 180 / std::numbers::pi;
  if (std::min(left, right) > std::max(width, 0.2 * sagitta) || bend_degrees < settings.min_curve_degrees ||
      bend_degrees > (headed ? settings.max_curved_arrow_degrees : settings.max_curve_degrees)) {
    return {};
  }
  const double stray = off_circle(path, at_length(path, length / 2));
  if (stray < 0 || stray > width / 2 + 0.03 * chord + 2) {
    return {};
  }
  found.kind = Kind::curve;
  for (int i = 0; i <= 4; ++i) {
    found.path.push_back(at_length(path, length * i / 4));
  }
  found.fit = std::clamp(1 - stray / chord, 0.0, 1.0);
  return found;
}

/** The bitmap's pixels in the stroke's cells, read as a straight open stroke or else a bent one. */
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
  const double width = raster::stroke_width(grid_of(pixels, bounds_of(pixels), 1));
  const Recognition straight = open_stroke(unscaled, pixels, width);
  return straight.kind != Kind::unknown ? straight : bent_stroke(unscaled, pixels, width);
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
  // A star drawn in crossing strokes encloses several holes, or one small one in its middle: it is
  // read from everything the paper around it doesn't reach, its strokes too.
  const auto crossed_star = [&]() {
    const Grid around = raster::dilate(outside, radius);
    std::vector<Pixel> filled;
    for (int y = 0; y < around.height; ++y) {
      for (int x = 0; x < around.width; ++x) {
        if (!around.at(x, y)) {
          filled.push_back({x + all_box.left - margin, y + all_box.top - margin});
        }
      }
    }
    return filled.empty() ? Recognition{} : closed_shape(settings, stroke, filled, width, scale, Inside::filled);
  };
  // A second sizeable hole is a divided shape, a figure eight, writing or a crossed star.
  if (enclosed.size() > 1 && enclosed[1]->pixels.size() * 10 >= enclosed[0]->pixels.size()) {
    return crossed_star();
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
    const Recognition star = crossed_star();
    return star.kind != Kind::unknown ? star : open_stroke_of(settings, stroke, ink, scale);
  }
  for (auto& pixel : inside) {
    pixel = {pixel.x + all_box.left - margin, pixel.y + all_box.top - margin};
  }
  return closed_shape(settings, stroke, inside, width, scale, Inside::paper);
}

/** The corners of a regular polygon round the origin, from `first_degrees`, with corners `inner` out between them for a star. */
std::vector<Point> regular(int corners, double first_degrees, double inner) {
  std::vector<Point> points;
  for (int i = 0; i < corners; ++i) {
    const double angle = (first_degrees + 360.0 * i / corners) * std::numbers::pi / 180;
    points.push_back({std::cos(angle), std::sin(angle)});
    if (inner > 0) {
      const double between = angle + std::numbers::pi / corners;
      points.push_back({inner * std::cos(between), inner * std::sin(between)});
    }
  }
  return points;
}

/** The points stretched to fill the box from -1 to 1 each way. */
std::vector<Point> boxed(std::vector<Point> points) {
  const auto [left, right] = std::ranges::minmax(points | std::views::transform(&Point::x));
  const auto [top, bottom] = std::ranges::minmax(points | std::views::transform(&Point::y));
  for (auto& p : points) {
    p = {(2 * p.x - left - right) / (right - left), (2 * p.y - top - bottom) / (bottom - top)};
  }
  return points;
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
    case Kind::triangle: return "triangle";
    case Kind::pentagon: return "pentagon";
    case Kind::hexagon: return "hexagon";
    case Kind::star: return "star";
    case Kind::arrow: return "arrow";
    case Kind::curve: return "curve";
    case Kind::elbow: return "elbow";
    case Kind::unknown: break;
  }
  return "unknown";
}

std::span<const Point> outline(Kind kind) {
  // A regular pentagram's inner corners lie this far out: cos 72 over cos 36.
  static const std::vector<Point> triangle{{0, -1}, {1, 1}, {-1, 1}};
  static const std::vector<Point> pentagon = boxed(regular(5, -90, 0));
  static const std::vector<Point> hexagon = boxed(regular(6, 0, 0));
  static const std::vector<Point> star = boxed(regular(5, -90, std::cos(0.4 * std::numbers::pi) / std::cos(0.2 * std::numbers::pi)));
  switch (kind) {
    case Kind::triangle: return triangle;
    case Kind::pentagon: return pentagon;
    case Kind::hexagon: return hexagon;
    case Kind::star: return star;
    default: return {};
  }
}

}  // namespace inkcast::sketch
