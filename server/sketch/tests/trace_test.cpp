#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "drawing.hpp"
#include "sketch/sketch.hpp"

namespace {

using namespace inkcast::sketch;
using namespace inkcast::sketch::test;

Canvas drawn(int width, int height, const std::vector<Path>& strokes, double radius) {
  Canvas canvas{.width = width, .height = height};
  for (const auto& stroke : strokes) {
    canvas.draw(stroke, radius);
  }
  return canvas;
}

Tracing trace(const Canvas& canvas) { return Tracer{}.trace(canvas.bitmap()); }

double distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

struct Box {
  double left = 0;
  double top = 0;
  double right = 0;
  double bottom = 0;
};

Box box_of(const Stroke& stroke) {
  Box box{stroke.points[0].x, stroke.points[0].y, stroke.points[0].x, stroke.points[0].y};
  for (const auto& point : stroke.points) {
    box.left = std::min(box.left, point.x);
    box.top = std::min(box.top, point.y);
    box.right = std::max(box.right, point.x);
    box.bottom = std::max(box.bottom, point.y);
  }
  return box;
}

/** Whether the stroke's box is within `slack` pixels of `expected` on every side. */
bool spans(const Stroke& stroke, const Box& expected, double slack) {
  const Box box = box_of(stroke);
  return std::abs(box.left - expected.left) <= slack && std::abs(box.top - expected.top) <= slack &&
         std::abs(box.right - expected.right) <= slack && std::abs(box.bottom - expected.bottom) <= slack;
}

/** Whether every point of the stroke is within `slack` pixels of the line through a and b. */
bool straight(const Stroke& stroke, Point a, Point b, double slack) {
  const double length = distance(a, b);
  return std::ranges::all_of(stroke.points, [&](Point p) {
    return std::abs((b.x - a.x) * (a.y - p.y) - (a.x - p.x) * (b.y - a.y)) / length <= slack;
  });
}

}  // namespace

TEST_CASE("an empty bitmap has no strokes and no width") {
  const Canvas canvas{.width = 80, .height = 60};
  const auto found = trace(canvas);
  CHECK(found.strokes.empty());
  CHECK(found.stroke_width == 0);
}

TEST_CASE("a straight line is one open stroke between its drawn ends") {
  for (std::uint64_t seed = 1; seed <= 10; ++seed) {
    Random random(seed);
    const Point from{30, 40 + random.next() * 100};
    const Point to{270, 40 + random.next() * 100};
    const Path line{from, to};
    const double radius = 1.0 + static_cast<double>(seed % 4) * 0.5;
    const auto found = trace(drawn(300, 180, {line}, radius));
    INFO("seed ", seed);
    REQUIRE(found.strokes.size() == 1);
    const auto& stroke = found.strokes[0];
    CHECK_FALSE(stroke.closed);
    CHECK(found.stroke_width == doctest::Approx(2 * radius + 1).epsilon(0.5));
    const Point start = stroke.points.front();
    const Point end = stroke.points.back();
    const double off = std::min(distance(start, from) + distance(end, to), distance(start, to) + distance(end, from));
    CHECK(off <= 4 * radius + 4);
  }
}

TEST_CASE("a hand-drawn circle is one closed stroke") {
  for (std::uint64_t seed = 1; seed <= 10; ++seed) {
    Random random(seed);
    const double r = 30 + random.next() * 120;
    const auto stroke = hand_arc({r + 20, r + 20}, r, r * 0.8, random.next() * 360, 360, random, {.wave = 1 + r / 100});
    const auto found = trace(drawn(static_cast<int>(2 * r) + 40, static_cast<int>(2 * r) + 40, {stroke}, 2));
    INFO("seed ", seed, ", radius ", r);
    REQUIRE(found.strokes.size() == 1);
    CHECK(found.strokes[0].closed);
    CHECK(distance(found.strokes[0].points.front(), found.strokes[0].points.back()) > 0);
    CHECK(spans(found.strokes[0], {20, 20 + 0.2 * r, 20 + 2 * r, 20 + 1.8 * r}, 4 + r / 25));
  }
}

TEST_CASE("a rectangle drawn as one outline is one closed stroke, its corners bends and not junctions") {
  for (const double radius : {1.0, 2.0, 3.0}) {
    Random random(static_cast<std::uint64_t>(radius * 10));
    Path outline;
    const std::vector<Point> corners{{30, 30}, {250, 30}, {250, 170}, {30, 170}, {30, 30}, {60, 30}};
    for (std::size_t i = 0; i + 1 < corners.size(); ++i) {
      const auto side = hand_line(corners[i], corners[i + 1], random, {.wave = 1.5, .jitter = 0.4, .overshoot = 0});
      outline.insert(outline.end(), side.begin(), side.end());
    }
    const auto found = trace(drawn(280, 200, {outline}, radius));
    INFO("radius ", radius);
    REQUIRE(found.strokes.size() == 1);
    CHECK(found.strokes[0].closed);
    CHECK(spans(found.strokes[0], {30, 30, 250, 170}, 6));
  }
}

TEST_CASE("a thick rectangle's corners leave no spurs behind") {
  Path outline{{40, 40}, {260, 40}, {260, 200}, {40, 200}, {40, 40}};
  const auto found = trace(drawn(300, 240, {outline}, 5));
  REQUIRE(found.strokes.size() == 1);
  CHECK(found.strokes[0].closed);
  CHECK(spans(found.strokes[0], {40, 40, 260, 200}, 4));
}

TEST_CASE("an arrow drawn up to a circle comes out as the circle and a separate shaft") {
  for (std::uint64_t seed = 1; seed <= 6; ++seed) {
    Random random(seed);
    const Point centre{220, 120};
    const double r = 70;
    const auto ring = hand_arc(centre, r, r, random.next() * 360, 365, random, {.wave = 1});
    // The arrow comes in from the left and stops on the outline, its head at the far end.
    const auto arrow = hand_arrow({centre.x - r, centre.y}, {30, centre.y + 10}, 16, 35, false, random, {.wave = 1});
    std::vector<Path> strokes = arrow;
    strokes.push_back(ring);
    const auto found = trace(drawn(320, 240, strokes, 2));
    INFO("seed ", seed);
    REQUIRE(found.strokes.size() >= 2);
    CHECK(found.strokes[0].closed);
    CHECK(spans(found.strokes[0], {centre.x - r, centre.y - r, centre.x + r, centre.y + r}, 8));
    const auto shaft = std::ranges::find_if(found.strokes, [&](const Stroke& stroke) {
      return !stroke.closed && box_of(stroke).right - box_of(stroke).left > 100;
    });
    REQUIRE(shaft != found.strokes.end());
    // A barb may stay on the shaft's end.
    const Point tail{centre.x - r, centre.y};
    const Point tip{30, centre.y + 10};
    CHECK(std::min(distance(shaft->points.front(), tail), distance(shaft->points.back(), tail)) <= 8);
    CHECK(std::min(distance(shaft->points.front(), tip), distance(shaft->points.back(), tip)) <= 18);
    CHECK(box_of(*shaft).right <= centre.x - r + 8);
  }
}

TEST_CASE("a line broken by a small aligned gap is bridged; a misaligned one is not") {
  const double radius = 2;
  SUBCASE("aligned") {
    const auto found = trace(drawn(300, 100, {{{20, 50}, {140, 52}}, {{165, 52.5}, {280, 55}}}, radius));
    REQUIRE(found.strokes.size() == 1);
    CHECK_FALSE(found.strokes[0].closed);
    CHECK(spans(found.strokes[0], {20, 50, 280, 55}, 4));
  }
  SUBCASE("offset sideways") {
    const auto found = trace(drawn(300, 100, {{{20, 40}, {140, 40}}, {{165, 60}, {280, 60}}}, radius));
    CHECK(found.strokes.size() == 2);
  }
  SUBCASE("at an angle") {
    const auto found = trace(drawn(300, 200, {{{20, 50}, {140, 50}}, {{160, 60}, {260, 160}}}, radius));
    CHECK(found.strokes.size() == 2);
  }
  SUBCASE("too far apart") {
    const auto found = trace(drawn(400, 100, {{{20, 50}, {140, 50}}, {{220, 50}, {380, 50}}}, radius));
    CHECK(found.strokes.size() == 2);
  }
}

TEST_CASE("two lines crossing are two straight strokes") {
  for (const double radius : {1.0, 2.0, 3.0}) {
    const Point a{30, 40};
    const Point b{270, 200};
    const Point c{40, 210};
    const Point d{260, 30};
    const auto found = trace(drawn(300, 240, {{a, b}, {c, d}}, radius));
    INFO("radius ", radius);
    REQUIRE(found.strokes.size() == 2);
    for (const auto& stroke : found.strokes) {
      CHECK_FALSE(stroke.closed);
      CHECK((straight(stroke, a, b, radius + 2) || straight(stroke, c, d, radius + 2)));
      CHECK(distance(stroke.points.front(), stroke.points.back()) > 250);
    }
  }
}

TEST_CASE("specks are dropped and strokes come longest first") {
  Canvas canvas = drawn(300, 200, {{{20, 50}, {280, 50}}, {{20, 120}, {150, 120}}}, 2);
  canvas.dot({200, 150}, 2);
  const auto found = trace(canvas);
  REQUIRE(found.strokes.size() == 2);
  CHECK(box_of(found.strokes[0]).right - box_of(found.strokes[0]).left >
        box_of(found.strokes[1]).right - box_of(found.strokes[1]).left);
}

TEST_CASE("points are in the bitmap's pixels") {
  const auto found = trace(drawn(200, 100, {{{50, 30}, {150, 30}}}, 1));
  REQUIRE(found.strokes.size() == 1);
  for (const auto& point : found.strokes[0].points) {
    CHECK(point.y == doctest::Approx(30).epsilon(0.05));
  }
  CHECK(box_of(found.strokes[0]).left == doctest::Approx(50).epsilon(0.05));
}
