#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

#include "sketch/sketch.hpp"

namespace inkcast::sketch::test {

/** splitmix64, so the drawings are the same on every platform. */
class Random {
 public:
  explicit Random(std::uint64_t seed) : state_(seed) {}

  /** Uniform in [0, 1). */
  double next() {
    state_ += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    z ^= z >> 31U;
    return static_cast<double>(z >> 11U) * 0x1.0p-53;
  }

  /** Uniform in [-amplitude, amplitude). */
  double symmetric(double amplitude) { return (next() * 2 - 1) * amplitude; }

 private:
  std::uint64_t state_;
};

using Path = std::vector<Point>;

/** A bitmap to draw pencil strokes into. */
struct Canvas {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> bits = std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);

  [[nodiscard]] Bitmap bitmap() const { return {width, height, bits}; }

  /** Stamps a round tip of `radius` along the stroke. */
  void draw(const Path& points, double radius) {
    for (std::size_t i = 0; i < points.size(); ++i) {
      const Point a = points[i];
      const Point b = points[i + 1 < points.size() ? i + 1 : i];
      const int steps = std::max(1, static_cast<int>(std::hypot(b.x - a.x, b.y - a.y) / 0.5));
      for (int step = 0; step <= steps; ++step) {
        const double t = static_cast<double>(step) / steps;
        dot({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}, radius);
      }
    }
  }

  void dot(Point centre, double radius) {
    const int reach = static_cast<int>(std::ceil(radius));
    for (int y = static_cast<int>(centre.y) - reach; y <= static_cast<int>(centre.y) + reach; ++y) {
      for (int x = static_cast<int>(centre.x) - reach; x <= static_cast<int>(centre.x) + reach; ++x) {
        if (x >= 0 && y >= 0 && x < width && y < height && std::hypot(x - centre.x, y - centre.y) <= radius) {
          bits[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] = 1;
        }
      }
    }
  }
};

/** How unsteady the hand is. */
struct Hand {
  /** Amplitude of the slow sideways wave along a stroke, in pixels. */
  double wave = 2.5;
  /** Amplitude of the per-point jitter. */
  double jitter = 0.6;
  /** How far a straight stroke may run past its ends. */
  double overshoot = 8;
};

/** A wobbly straight stroke from `from` to `to`, running past each end by up to the hand's overshoot. */
inline Path hand_line(Point from, Point to, Random& random, const Hand& hand) {
  const double length = std::hypot(to.x - from.x, to.y - from.y);
  const Point along{(to.x - from.x) / length, (to.y - from.y) / length};
  const double start = -random.next() * hand.overshoot;
  const double end = length + random.next() * hand.overshoot;
  const double phase = random.next() * 2 * std::numbers::pi;
  Path points;
  for (double s = start; s <= end; s += 4) {
    const double off = hand.wave * std::sin(phase + s / length * 2.5 * std::numbers::pi) + random.symmetric(hand.jitter);
    points.push_back({from.x + along.x * s - along.y * off, from.y + along.y * s + along.x * off});
  }
  return points;
}

/** The point turned by `degrees` about `centre`. */
inline Point turned(Point point, Point centre, double degrees) {
  const double angle = degrees * std::numbers::pi / 180;
  const double dx = point.x - centre.x;
  const double dy = point.y - centre.y;
  return {centre.x + dx * std::cos(angle) - dy * std::sin(angle), centre.y + dx * std::sin(angle) + dy * std::cos(angle)};
}

/** Four strokes through the corners of a box turned by `tilt` degrees, overshooting at each corner. */
inline std::vector<Path> hand_rectangle(Point top_left, Point bottom_right, double tilt, Random& random, const Hand& hand) {
  const Point centre{(top_left.x + bottom_right.x) / 2, (top_left.y + bottom_right.y) / 2};
  const std::vector<Point> corners{turned(top_left, centre, tilt), turned({bottom_right.x, top_left.y}, centre, tilt),
                                   turned(bottom_right, centre, tilt), turned({top_left.x, bottom_right.y}, centre, tilt)};
  std::vector<Path> sides;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    sides.push_back(hand_line(corners[i], corners[(i + 1) % corners.size()], random, hand));
  }
  return sides;
}

/** Four strokes between the midpoints of a box's sides. */
inline std::vector<Path> hand_diamond(Point top_left, Point bottom_right, Random& random, const Hand& hand) {
  const Point centre{(top_left.x + bottom_right.x) / 2, (top_left.y + bottom_right.y) / 2};
  const std::vector<Point> corners{{centre.x, top_left.y}, {bottom_right.x, centre.y}, {centre.x, bottom_right.y}, {top_left.x, centre.y}};
  std::vector<Path> sides;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    sides.push_back(hand_line(corners[i], corners[(i + 1) % corners.size()], random, hand));
  }
  return sides;
}

/**
 * One stroke round an ellipse (or part of one), from `start_degrees` through `sweep_degrees`: a
 * full ellipse that doesn't quite close sweeps a little under 360, one that overlaps a little over.
 */
inline Path hand_arc(Point centre, double rx, double ry, double start_degrees, double sweep_degrees, Random& random,
                       const Hand& hand) {
  const double phase = random.next() * 2 * std::numbers::pi;
  const int steps = std::max(8, static_cast<int>(std::abs(sweep_degrees) / 3));
  Path points;
  for (int i = 0; i <= steps; ++i) {
    const double angle = (start_degrees + sweep_degrees * i / steps) * std::numbers::pi / 180;
    const double wobble = 1 + (hand.wave * std::sin(phase + 3 * angle) + random.symmetric(hand.jitter)) / std::max(rx, ry);
    points.push_back({centre.x + rx * wobble * std::cos(angle), centre.y + ry * wobble * std::sin(angle)});
  }
  return points;
}

/** A shaft from `tail` to `tip`, with barbs of `head` pixels swept back by `spread` degrees at the tip (and the tail when `both`). */
inline std::vector<Path> hand_arrow(Point tail, Point tip, double head, double spread, bool both, Random& random,
                                      const Hand& hand) {
  std::vector<Path> strokes{hand_line(tail, tip, random, {.wave = hand.wave, .jitter = hand.jitter, .overshoot = 2})};
  const auto barbs = [&](Point at, Point from) {
    const double length = std::hypot(from.x - at.x, from.y - at.y);
    const Point back{(from.x - at.x) / length * head, (from.y - at.y) / length * head};
    for (const double side : {spread, -spread}) {
      const Point end = turned({at.x + back.x, at.y + back.y}, at, side + random.symmetric(4));
      strokes.push_back(hand_line(at, end, random, {.wave = 0.5, .jitter = hand.jitter, .overshoot = 1}));
    }
  };
  barbs(tip, tail);
  if (both) {
    barbs(tail, tip);
  }
  return strokes;
}

/** The corners of a regular polygon of `radius` about `centre`, the first at `first_degrees` (clockwise from the x axis, y down). */
inline std::vector<Point> regular_corners(Point centre, double radius, int corners, double first_degrees) {
  std::vector<Point> points;
  for (int i = 0; i < corners; ++i) {
    const double angle = (first_degrees + 360.0 * i / corners) * std::numbers::pi / 180;
    points.push_back({centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)});
  }
  return points;
}

/** The ten corners of a five-pointed star's outline, its points `radius` out and its inner corners `inner` of that. */
inline std::vector<Point> star_corners(Point centre, double radius, double inner, double first_degrees) {
  std::vector<Point> points;
  for (int i = 0; i < 10; ++i) {
    const double angle = (first_degrees + 36.0 * i) * std::numbers::pi / 180;
    const double r = i % 2 == 0 ? radius : radius * inner;
    points.push_back({centre.x + r * std::cos(angle), centre.y + r * std::sin(angle)});
  }
  return points;
}

/** One stroke along each side of the closed polygon through `corners`, overshooting at each corner. */
inline std::vector<Path> hand_polygon(const std::vector<Point>& corners, Random& random, const Hand& hand) {
  std::vector<Path> sides;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    sides.push_back(hand_line(corners[i], corners[(i + 1) % corners.size()], random, hand));
  }
  return sides;
}

/** One unbroken stroke through the points in turn, wobbling along each leg but meeting each point. */
inline Path hand_path(const std::vector<Point>& points, Random& random, const Hand& hand) {
  Path path{points.front()};
  for (std::size_t i = 1; i < points.size(); ++i) {
    const Path leg = hand_line(points[i - 1], points[i], random, {.wave = hand.wave, .jitter = hand.jitter, .overshoot = 0});
    path.insert(path.end(), leg.begin() + 1, leg.end());
    path.push_back(points[i]);
  }
  return path;
}

/** Two barbs of `head` pixels at `tip`, swept back by `spread` degrees from the direction it was reached from, `from`. */
inline std::vector<Path> hand_barbs(Point tip, Point from, double head, double spread, Random& random, const Hand& hand) {
  const double length = std::hypot(from.x - tip.x, from.y - tip.y);
  const Point back{(from.x - tip.x) / length * head, (from.y - tip.y) / length * head};
  std::vector<Path> barbs;
  for (const double side : {spread, -spread}) {
    const Point end = turned({tip.x + back.x, tip.y + back.y}, tip, side + random.symmetric(4));
    barbs.push_back(hand_line(tip, end, random, {.wave = 0.5, .jitter = hand.jitter, .overshoot = 1}));
  }
  return barbs;
}

}  // namespace inkcast::sketch::test
