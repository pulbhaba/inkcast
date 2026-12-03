// Renders the page fixtures in fixtures/: flattened A4 pages as the phone would send them, with
// paper texture, sensor noise and up to 2 px of registration jitter between consecutive frames.
//
//   make-fixtures <output dir>
//
// The output is deterministic (own PRNG, fixed seeds), so re-running it reproduces the committed JPEGs.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include "image/codec.hpp"
#include "image/image.hpp"

namespace {

namespace fs = std::filesystem;
using inkcast::image::RgbImage;

constexpr int page_width = 1131;
constexpr int page_height = 1600;

struct Color {
  double r = 0;
  double g = 0;
  double b = 0;
};

constexpr Color paper_color{238, 235, 226};
constexpr Color ink_color{32, 36, 64};
constexpr Color skin_color{124, 88, 72};

/** splitmix64: small, fast and the same on every platform, unlike the std distributions. */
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

  /** Roughly normal, from the sum of four uniforms. */
  double gaussian(double sigma) { return (next() + next() + next() + next() - 2) * sigma * std::sqrt(3.0); }

 private:
  std::uint64_t state_;
};

struct Point {
  double x = 0;
  double y = 0;
};

/** A float canvas, so blending doesn't band before the final rounding. */
struct Canvas {
  int width = page_width;
  int height = page_height;
  std::vector<Color> pixels = std::vector<Color>(static_cast<std::size_t>(page_width) * page_height);

  Color& at(int x, int y) { return pixels[inkcast::image::pixel_index(x, y, width)]; }
};

void blend(Color& pixel, const Color& over, double alpha) {
  pixel.r += (over.r - pixel.r) * alpha;
  pixel.g += (over.g - pixel.g) * alpha;
  pixel.b += (over.b - pixel.b) * alpha;
}

/** Smooth value noise on a `cell`-pixel lattice, in [-1, 1]. */
class ValueNoise {
 public:
  ValueNoise(int cell, std::uint64_t seed) : cell_(cell), columns_(page_width / cell + 3), rows_(page_height / cell + 3) {
    Random random(seed);
    lattice_.resize(static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_));
    for (auto& value : lattice_) {
      value = random.symmetric(1.0);
    }
  }

  [[nodiscard]] double at(double x, double y) const {
    const double gx = std::clamp(x / cell_ + 1, 0.0, columns_ - 2.0);
    const double gy = std::clamp(y / cell_ + 1, 0.0, rows_ - 2.0);
    const int x0 = static_cast<int>(gx);
    const int y0 = static_cast<int>(gy);
    const double tx = smooth(gx - x0);
    const double ty = smooth(gy - y0);
    const double top = lerp(lattice(x0, y0), lattice(x0 + 1, y0), tx);
    const double bottom = lerp(lattice(x0, y0 + 1), lattice(x0 + 1, y0 + 1), tx);
    return lerp(top, bottom, ty);
  }

 private:
  static double smooth(double t) { return t * t * (3 - 2 * t); }
  static double lerp(double a, double b, double t) { return a + (b - a) * t; }
  [[nodiscard]] double lattice(int x, int y) const { return lattice_[inkcast::image::pixel_index(x, y, columns_)]; }

  int cell_;
  int columns_;
  int rows_;
  std::vector<double> lattice_;
};

/** The sheet itself: fibre texture that moves with the page, plus a fixed soft falloff from the desk lamp. */
Canvas paper(Point offset) {
  const ValueNoise coarse(96, 11);
  const ValueNoise fine(9, 12);
  Canvas canvas;
  for (int y = 0; y < canvas.height; ++y) {
    for (int x = 0; x < canvas.width; ++x) {
      const double px = x - offset.x;
      const double py = y - offset.y;
      const double texture = 5 * coarse.at(px, py) + 2.5 * fine.at(px, py);
      const double dx = (x - canvas.width * 0.45) / canvas.width;
      const double dy = (y - canvas.height * 0.4) / canvas.height;
      const double lamp = 1 - 0.08 * (dx * dx + dy * dy);
      canvas.at(x, y) = {(paper_color.r + texture) * lamp, (paper_color.g + texture) * lamp,
                         (paper_color.b + texture * 1.1) * lamp};
    }
  }
  return canvas;
}

/** Stamps an anti-aliased pen tip along the polyline. */
void stroke(Canvas& canvas, std::span<const Point> points, double radius, Point offset) {
  for (std::size_t i = 1; i < points.size(); ++i) {
    const Point a{points[i - 1].x + offset.x, points[i - 1].y + offset.y};
    const Point b{points[i].x + offset.x, points[i].y + offset.y};
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    const int steps = std::max(1, static_cast<int>(length / 0.5));
    for (int step = 0; step <= steps; ++step) {
      const double t = static_cast<double>(step) / steps;
      const Point centre{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
      const int reach = static_cast<int>(std::ceil(radius + 1));
      for (int y = static_cast<int>(centre.y) - reach; y <= static_cast<int>(centre.y) + reach; ++y) {
        for (int x = static_cast<int>(centre.x) - reach; x <= static_cast<int>(centre.x) + reach; ++x) {
          if (x < 0 || y < 0 || x >= canvas.width || y >= canvas.height) {
            continue;
          }
          const double coverage = std::clamp(radius + 0.5 - std::hypot(x - centre.x, y - centre.y), 0.0, 1.0);
          // A real pen darkens; repeated stamps along one stroke never go past the ink colour.
          Color& pixel = canvas.at(x, y);
          const Color before = pixel;
          blend(pixel, ink_color, coverage * 0.9);
          pixel = {std::min(before.r, pixel.r), std::min(before.g, pixel.g), std::min(before.b, pixel.b)};
        }
      }
    }
  }
}

/** A wobbly hand-drawn line from `from` to `to` that overshoots both ends a little. */
std::vector<Point> hand_line(Point from, Point to, Random& random) {
  const double length = std::hypot(to.x - from.x, to.y - from.y);
  const Point along{(to.x - from.x) / length, (to.y - from.y) / length};
  const Point across{-along.y, along.x};
  const double start = -random.next() * 12;
  const double end = length + random.next() * 12;
  const double phase = random.next() * 2 * std::numbers::pi;
  const double wave = 2 + random.next() * 2;
  std::vector<Point> points;
  for (double s = start; s <= end; s += 6) {
    const double offset = wave * std::sin(phase + s / length * 2.5 * std::numbers::pi) + random.symmetric(0.6);
    points.push_back({from.x + along.x * s + across.x * offset, from.y + along.y * s + across.y * offset});
  }
  return points;
}

/** Corners of the drawn rectangle, so the tests and the generator agree on where it is. */
constexpr Point rect_top_left{300, 520};
constexpr Point rect_bottom_right{830, 900};

void draw_rectangle(Canvas& canvas, Point offset) {
  Random random(21);
  const std::array<Point, 4> corners{rect_top_left, Point{rect_bottom_right.x + 6, rect_top_left.y - 4},
                                     rect_bottom_right, Point{rect_top_left.x - 5, rect_bottom_right.y + 3}};
  for (std::size_t side = 0; side < corners.size(); ++side) {
    const auto line = hand_line(corners[side], corners[(side + 1) % corners.size()], random);
    stroke(canvas, line, 2.6, offset);
  }
}

/** "API" in three letters of pen strokes, about 120 px tall, centred in the rectangle. */
void draw_label(Canvas& canvas, Point offset) {
  Random random(31);
  auto jitter = [&random](std::vector<Point> points) {
    for (auto& point : points) {
      point.x += random.symmetric(1.2);
      point.y += random.symmetric(1.2);
    }
    return points;
  };
  const double top = 650;
  const double bottom = 770;
  // A
  stroke(canvas, jitter({{430, bottom}, {455, (top + bottom) / 2}, {478, top}}), 2.2, offset);
  stroke(canvas, jitter({{478, top}, {500, (top + bottom) / 2}, {526, bottom}}), 2.2, offset);
  stroke(canvas, jitter({{446, 728}, {478, 726}, {510, 729}}), 2.2, offset);
  // P
  stroke(canvas, jitter({{560, bottom}, {560, (top + bottom) / 2}, {561, top}}), 2.2, offset);
  std::vector<Point> bowl;
  for (int i = 0; i <= 16; ++i) {
    const double angle = -std::numbers::pi / 2 + std::numbers::pi * i / 16;
    bowl.push_back({561 + 40 * std::cos(angle), top + 32 + 32 * std::sin(angle)});
  }
  stroke(canvas, jitter(bowl), 2.2, offset);
  // I
  stroke(canvas, jitter({{650, top}, {651, (top + bottom) / 2}, {649, bottom}}), 2.2, offset);
}

/** A hand reaching in from the bottom right: palm, four fingers and the wrist, with a soft edge. */
void draw_hand(Canvas& canvas, Point offset) {
  struct Capsule {
    Point a;
    Point b;
    double radius;
  };
  const std::array<Capsule, 6> parts{{
      {{860, 1240}, {900, 1330}, 150},   // palm
      {{960, 1420}, {1180, 1700}, 120},  // wrist
      {{760, 1130}, {640, 960}, 34},     // index finger
      {{830, 1100}, {760, 900}, 36},     // middle finger
      {{900, 1110}, {870, 930}, 33},     // ring finger
      {{970, 1150}, {980, 1000}, 28},    // little finger
  }};
  auto distance_to = [](Point p, const Capsule& c) {
    const double vx = c.b.x - c.a.x;
    const double vy = c.b.y - c.a.y;
    const double t = std::clamp(((p.x - c.a.x) * vx + (p.y - c.a.y) * vy) / (vx * vx + vy * vy), 0.0, 1.0);
    return std::hypot(p.x - (c.a.x + vx * t), p.y - (c.a.y + vy * t)) - c.radius;
  };
  for (int y = 0; y < canvas.height; ++y) {
    for (int x = 0; x < canvas.width; ++x) {
      const Point p{x - offset.x, y - offset.y};
      double inside = 1e9;
      for (const auto& part : parts) {
        inside = std::min(inside, distance_to(p, part));
      }
      const double alpha = std::clamp(0.5 - inside / 6, 0.0, 1.0);
      if (alpha > 0) {
        // Darker towards the wrist, where the hand is further from the lamp.
        const double shade = 1 - 0.25 * std::clamp((y - 1000.0) / 600, 0.0, 1.0);
        blend(canvas.at(x, y), {skin_color.r * shade, skin_color.g * shade, skin_color.b * shade}, alpha);
      }
    }
  }
}

/** The lamp moved: brightness falls from 100% at the top left to 55% at the bottom right. */
void shift_lighting(Canvas& canvas) {
  for (int y = 0; y < canvas.height; ++y) {
    for (int x = 0; x < canvas.width; ++x) {
      const double t = (static_cast<double>(x) / canvas.width + static_cast<double>(y) / canvas.height) / 2;
      const double gain = 1 - 0.45 * t;
      Color& pixel = canvas.at(x, y);
      pixel = {pixel.r * gain, pixel.g * gain, pixel.b * gain};
    }
  }
}

RgbImage to_image(const Canvas& canvas, std::uint64_t noise_seed) {
  Random random(noise_seed);
  RgbImage image{canvas.width, canvas.height, inkcast::image::Bytes(canvas.pixels.size() * 3)};
  auto channel = [&random](double value) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value + random.gaussian(2.5)), 0L, 255L));
  };
  for (std::size_t i = 0; i < canvas.pixels.size(); ++i) {
    image.pixels[i * 3] = channel(canvas.pixels[i].r);
    image.pixels[i * 3 + 1] = channel(canvas.pixels[i].g);
    image.pixels[i * 3 + 2] = channel(canvas.pixels[i].b);
  }
  return image;
}

enum class Drawing { blank, rectangle, rectangle_and_label };
enum class Scene { page_only, hand_over_page, lamp_moved };

struct Frame {
  std::string name;
  Drawing drawing;
  Scene scene;
  Point jitter;
};

RgbImage render(const Frame& frame, std::uint64_t noise_seed) {
  Canvas canvas = paper(frame.jitter);
  if (frame.drawing != Drawing::blank) {
    draw_rectangle(canvas, frame.jitter);
  }
  if (frame.drawing == Drawing::rectangle_and_label) {
    draw_label(canvas, frame.jitter);
  }
  switch (frame.scene) {
    case Scene::page_only:
      break;
    case Scene::hand_over_page:
      draw_hand(canvas, frame.jitter);
      break;
    case Scene::lamp_moved:
      shift_lighting(canvas);
      break;
  }
  return to_image(canvas, noise_seed);
}

}  // namespace

int main(int argc, char* argv[]) {
  if (argc != 2) {
    std::cerr << "Usage: make-fixtures <output dir>\n";
    return 2;
  }
  const fs::path out_dir = argv[1];
  fs::create_directories(out_dir);
  const std::array<Frame, 6> frames{{
      {"01-clean.jpg", Drawing::blank, Scene::page_only, {0, 0}},
      {"02-clean-again.jpg", Drawing::blank, Scene::page_only, {1, -1}},
      {"03-rectangle.jpg", Drawing::rectangle, Scene::page_only, {-1, 0}},
      {"04-label.jpg", Drawing::rectangle_and_label, Scene::page_only, {1, 1}},
      {"05-hand.jpg", Drawing::rectangle_and_label, Scene::hand_over_page, {0, 2}},
      {"06-lighting.jpg", Drawing::rectangle_and_label, Scene::lamp_moved, {-1, 1}},
  }};
  std::uint64_t noise_seed = 100;
  for (const auto& frame : frames) {
    const auto jpeg = inkcast::image::encode_jpeg(render(frame, noise_seed++));
    std::ofstream(out_dir / frame.name, std::ios::binary)
        .write(reinterpret_cast<const char*>(jpeg.data()), static_cast<std::streamsize>(jpeg.size()));
    std::cout << frame.name << ": " << jpeg.size() / 1024 << " KB\n";
  }
  return 0;
}
