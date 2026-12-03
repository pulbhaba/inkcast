#include <cmath>
#include <cstdint>
#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "drawing.hpp"
#include "sketch/sketch.hpp"

namespace {

using namespace inkcast::sketch;
using namespace inkcast::sketch::test;

Recognition recognise(const Canvas& canvas) { return Recogniser{}.recognise(canvas.bitmap()); }

Canvas drawn(int width, int height, const std::vector<Stroke>& strokes, double radius) {
  Canvas canvas{.width = width, .height = height};
  for (const auto& stroke : strokes) {
    canvas.draw(stroke, radius);
  }
  return canvas;
}

double distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

/** A pen tip from 1 to 3 px in radius: strokes 2 to 6 px wide. */
double radius_for(std::uint64_t seed) { return 1.0 + static_cast<double>(seed % 5) * 0.5; }

}  // namespace

TEST_CASE("hand-drawn rectangles, a little turned, overshooting or not quite closed, are rectangles") {
  for (std::uint64_t seed = 1; seed <= 30; ++seed) {
    Random random(seed);
    const double tilt = random.symmetric(5);
    const double size = 50 + random.next() * 450;
    const double aspect = 0.5 + random.next();
    const Hand hand{.wave = 1 + size / 150, .jitter = 0.6, .overshoot = seed % 3 == 0 ? 0 : size / 25};
    auto sides = hand_rectangle({20, 20}, {20 + size, 20 + size * aspect}, tilt, random, hand);
    if (seed % 3 == 0) {
      // The last side stops short of the first corner.
      sides.back().resize(sides.back().size() * 15 / 16);
    }
    const auto canvas = drawn(static_cast<int>(size) + 40, static_cast<int>(size * aspect) + 40, sides, radius_for(seed));
    INFO("seed ", seed, ", size ", size, ", tilt ", tilt);
    const auto found = recognise(canvas);
    CHECK(name(found.kind) == "rectangle");
  }
}

TEST_CASE("one stroke round with rounded corners is still a rectangle") {
  Random random(5);
  Stroke stroke;
  const double r = 18;
  const auto corner = [&](double cx, double cy, double from) {
    for (int i = 0; i <= 6; ++i) {
      const double angle = (from + 15.0 * i) * std::numbers::pi / 180;
      stroke.push_back({cx + r * std::cos(angle) + random.symmetric(0.6), cy + r * std::sin(angle) + random.symmetric(0.6)});
    }
  };
  corner(220, 38, -90);
  corner(220, 140, 0);
  corner(38, 140, 90);
  corner(38, 38, 180);
  stroke.push_back({214, 20});  // past the start, overlapping the first side
  CHECK(name(recognise(drawn(260, 180, {stroke}, 2)).kind) == "rectangle");
}

TEST_CASE("hand-drawn ellipses and circles are ellipses, closed with a gap or an overlap") {
  for (std::uint64_t seed = 1; seed <= 30; ++seed) {
    Random random(seed);
    const double rx = 25 + random.next() * 250;
    const double ry = rx * (0.5 + random.next() * 0.6);
    const double sweep = seed % 2 == 0 ? 352 : 380;
    const auto stroke = hand_arc({rx + 20, ry + 20}, rx, ry, random.next() * 360, sweep, random, {.wave = 1 + rx / 100});
    INFO("seed ", seed, ", rx ", rx, ", ry ", ry);
    CHECK(name(recognise(drawn(static_cast<int>(2 * rx) + 40, static_cast<int>(2 * ry) + 40, {stroke}, radius_for(seed))).kind) ==
          "ellipse");
  }
}

TEST_CASE("hand-drawn diamonds are diamonds") {
  for (std::uint64_t seed = 1; seed <= 30; ++seed) {
    Random random(seed);
    const double size = 60 + random.next() * 400;
    const double aspect = 0.6 + random.next() * 0.6;
    const auto sides = hand_diamond({20, 20}, {20 + size, 20 + size * aspect}, random, {.wave = 1 + size / 200, .overshoot = size / 30});
    INFO("seed ", seed, ", size ", size);
    CHECK(name(recognise(drawn(static_cast<int>(size) + 40, static_cast<int>(size * aspect) + 40, sides, radius_for(seed))).kind) ==
          "diamond");
  }
}

TEST_CASE("a straight stroke in any direction is a line between its ends") {
  const std::vector<std::pair<Point, Point>> ends{
      {{20, 100}, {380, 104}}, {{200, 20}, {196, 380}}, {{30, 30}, {370, 370}}, {{370, 40}, {40, 300}}, {{20, 60}, {120, 70}}};
  std::uint64_t seed = 1;
  for (const auto& [from, to] : ends) {
    Random random(seed);
    const auto stroke = hand_line(from, to, random, {.wave = 2, .overshoot = 0});
    INFO("from ", from.x, ",", from.y, " to ", to.x, ",", to.y);
    const auto found = recognise(drawn(400, 400, {stroke}, radius_for(seed++)));
    REQUIRE(name(found.kind) == "line");
    const bool forwards = distance(found.start, from) < distance(found.start, to);
    CHECK(distance(forwards ? found.start : found.end, from) < 12);
    CHECK(distance(forwards ? found.end : found.start, to) < 12);
  }
}

TEST_CASE("arrows in every direction are arrows, with the head at the tip") {
  const std::vector<std::pair<Point, Point>> tails_and_tips{{{20, 200}, {380, 200}}, {{380, 210}, {20, 200}}, {{200, 20}, {205, 380}},
                                                            {{200, 380}, {200, 20}}, {{40, 40}, {360, 360}}, {{360, 60}, {60, 340}},
                                                            {{30, 150}, {160, 120}}};
  std::uint64_t seed = 1;
  for (const auto& [tail, tip] : tails_and_tips) {
    Random random(seed);
    const double head = 18 + random.next() * 25;
    const auto strokes = hand_arrow(tail, tip, head, 25 + random.next() * 15, false, random, {.wave = 1.5});
    INFO("tail ", tail.x, ",", tail.y, " tip ", tip.x, ",", tip.y, " head ", head);
    const auto found = recognise(drawn(400, 400, strokes, radius_for(seed++)));
    REQUIRE(name(found.kind) == "arrow");
    CHECK(found.head_at_start != found.head_at_end);
    const Point at_head = found.head_at_end ? found.end : found.start;
    const Point at_tail = found.head_at_end ? found.start : found.end;
    CHECK(distance(at_head, tip) < 12);
    CHECK(distance(at_tail, tail) < 12);
  }
}

TEST_CASE("a double-headed arrow has a head at each end") {
  Random random(3);
  const auto horizontal = recognise(drawn(400, 120, hand_arrow({20, 60}, {380, 58}, 30, 30, true, random, {}), 2));
  CHECK(name(horizontal.kind) == "arrow");
  CHECK((horizontal.head_at_start && horizontal.head_at_end));
  const auto diagonal = recognise(drawn(320, 320, hand_arrow({20, 300}, {300, 20}, 26, 35, true, random, {}), 1.5));
  CHECK(name(diagonal.kind) == "arrow");
  CHECK((diagonal.head_at_start && diagonal.head_at_end));
}

TEST_CASE("handwriting, scribbles, curves and crowded ink are unknown") {
  Random random(7);
  SUBCASE("a joined-up word") {
    Stroke word;
    for (double t = 0; t < 7 * 2 * std::numbers::pi; t += 0.2) {
      word.push_back({20 + 9 * t - 14 * std::sin(t), 60 - 22 * std::cos(t) + random.symmetric(1)});
    }
    CHECK(name(recognise(drawn(460, 110, {word}, 2)).kind) == "unknown");
  }
  SUBCASE("letters") {
    const std::vector<Stroke> letters{{{20, 120}, {45, 20}, {70, 120}}, {{32, 75}, {58, 75}},
                                      {{100, 120}, {100, 20}, {140, 30}, {140, 65}, {100, 70}},
                                      {{180, 20}, {180, 120}}};
    CHECK(name(recognise(drawn(220, 140, letters, 2.5)).kind) == "unknown");
  }
  SUBCASE("a zigzag") {
    Stroke zigzag;
    for (int i = 0; i <= 8; ++i) {
      zigzag.push_back({20.0 + 45 * i, i % 2 == 0 ? 30.0 : 110.0});
    }
    CHECK(name(recognise(drawn(400, 140, {zigzag}, 2)).kind) == "unknown");
  }
  SUBCASE("a gentle zigzag along a line") {
    Stroke zigzag;
    for (int i = 0; i <= 10; ++i) {
      zigzag.push_back({20.0 + 36 * i, i % 2 == 0 ? 40.0 : 64.0});
    }
    CHECK(name(recognise(drawn(400, 100, {zigzag}, 2)).kind) == "unknown");
  }
  SUBCASE("a half circle and a shallow arc") {
    CHECK(name(recognise(drawn(400, 240, {hand_arc({200, 30}, 170, 170, 0, 180, random, {})}, 2)).kind) == "unknown");
    CHECK(name(recognise(drawn(400, 200, {hand_arc({200, 400}, 360, 360, 240, 60, random, {.wave = 1})}, 2)).kind) == "unknown");
  }
  SUBCASE("a curved arrow") {
    auto strokes = hand_arrow({300, 40}, {40, 40}, 25, 30, false, random, {});
    strokes[0] = hand_arc({170, 40}, 130, 120, 0, 180, random, {});
    CHECK(name(recognise(drawn(340, 200, strokes, 2)).kind) == "unknown");
  }
  SUBCASE("two separate boxes") {
    auto boxes = hand_rectangle({20, 20}, {160, 120}, 0, random, {});
    const auto second = hand_rectangle({220, 20}, {380, 120}, 0, random, {});
    boxes.insert(boxes.end(), second.begin(), second.end());
    CHECK(name(recognise(drawn(400, 140, boxes, 2)).kind) == "unknown");
  }
  SUBCASE("a box with writing inside") {
    auto strokes = hand_rectangle({20, 20}, {320, 200}, 0, random, {});
    const std::vector<Stroke> letters{{{100, 150}, {120, 70}, {140, 150}}, {{108, 120}, {132, 120}},
                                      {{170, 70}, {170, 150}}, {{200, 70}, {230, 150}}, {{230, 70}, {200, 150}}};
    strokes.insert(strokes.end(), letters.begin(), letters.end());
    CHECK(name(recognise(drawn(340, 220, strokes, 2)).kind) == "unknown");
  }
  SUBCASE("a box with writing touching its side") {
    auto strokes = hand_rectangle({20, 20}, {320, 200}, 0, random, {});
    strokes.push_back({{60, 200}, {80, 120}, {100, 200}});
    strokes.push_back({{140, 200}, {140, 120}, {180, 130}, {140, 160}});
    CHECK(name(recognise(drawn(340, 220, strokes, 2)).kind) == "unknown");
  }
  SUBCASE("a box divided in two") {
    auto strokes = hand_rectangle({20, 20}, {320, 200}, 0, random, {.overshoot = 0});
    strokes.push_back({{170, 20}, {170, 200}});
    CHECK(name(recognise(drawn(340, 220, strokes, 2)).kind) == "unknown");
  }
  SUBCASE("a triangle") {
    const Stroke triangle{{160, 20}, {300, 220}, {20, 220}, {160, 20}};
    CHECK(name(recognise(drawn(320, 240, {triangle}, 2)).kind) == "unknown");
  }
  SUBCASE("a single dot") {
    Canvas canvas{.width = 40, .height = 40};
    canvas.dot({20, 20}, 4);
    CHECK(name(recognise(canvas).kind) == "unknown");
  }
  SUBCASE("a line with a hook at one end") {
    const Stroke hook{{20, 60}, {300, 60}, {300, 30}, {280, 20}};
    CHECK(name(recognise(drawn(320, 100, {hook}, 2)).kind) == "unknown");
  }
  SUBCASE("a plus sign") {
    CHECK(name(recognise(drawn(200, 200, {{{20, 100}, {180, 100}}, {{100, 20}, {100, 180}}}, 2)).kind) == "unknown");
  }
  SUBCASE("nothing") {
    CHECK(name(recognise(Canvas{.width = 30, .height = 30}).kind) == "unknown");
    CHECK(name(Recogniser{}.recognise({}).kind) == "unknown");
  }
}

TEST_CASE("lines and arrows of any length, direction and pen are never misread, and seldom unknown") {
  int unknown = 0;
  for (std::uint64_t seed = 1; seed <= 90; ++seed) {
    Random random(seed);
    const double angle = random.next() * 2 * std::numbers::pi;
    const double length = 80 + random.next() * 400;
    const Point tail{250 - std::cos(angle) * length / 2, 250 - std::sin(angle) * length / 2};
    const Point tip{250 + std::cos(angle) * length / 2, 250 + std::sin(angle) * length / 2};
    const auto heads = seed % 3;  // none, one or two
    const Hand hand{.wave = 1 + length / 200, .jitter = 0.6, .overshoot = 0};
    const double head = std::min(15 + random.next() * 25, 0.25 * length);
    const auto strokes = heads == 0 ? std::vector<Stroke>{hand_line(tail, tip, random, hand)}
                                    : hand_arrow(tail, tip, head, 25 + random.next() * 20, heads == 2, random, hand);
    INFO("seed ", seed, ", heads ", heads, ", length ", length, ", angle ", angle * 180 / std::numbers::pi);
    const auto found = recognise(drawn(500, 500, strokes, radius_for(seed)));
    if (found.kind == Kind::unknown) {
      ++unknown;
      continue;
    }
    CHECK(name(found.kind) == (heads == 0 ? "line" : "arrow"));
    CHECK(static_cast<std::uint64_t>(found.head_at_start) + static_cast<std::uint64_t>(found.head_at_end) == heads);
  }
  CHECK(unknown <= 3);
}

TEST_CASE("scribbles, arcs and words are never read as anything") {
  for (std::uint64_t seed = 1; seed <= 90; ++seed) {
    Random random(seed);
    std::vector<Stroke> strokes;
    const auto shape = seed % 3;
    if (shape == 0) {
      // A scribble: a few strokes between random points, each turning sharply.
      Stroke scribble{{50 + random.next() * 300, 50 + random.next() * 300}};
      for (int i = 0; i < 3 + static_cast<int>(seed % 4); ++i) {
        scribble.push_back({50 + random.next() * 300, 50 + random.next() * 300});
      }
      strokes.push_back(scribble);
    } else if (shape == 1) {
      // An open arc of a quarter to five sixths of a turn.
      strokes.push_back(hand_arc({200, 200}, 60 + random.next() * 120, 60 + random.next() * 120, random.next() * 360,
                                 90 + random.next() * 210, random, {}));
    } else {
      // A joined-up word of a few loops.
      Stroke word;
      const double size = 10 + random.next() * 20;
      for (double t = 0; t < (2 + static_cast<double>(seed % 5)) * 2 * std::numbers::pi; t += 0.2) {
        word.push_back({40 + size * (t / 2 - 0.8 * std::sin(t)), 200 - size * 1.5 * std::cos(t) + random.symmetric(1)});
      }
      strokes.push_back(word);
    }
    INFO("seed ", seed, ", shape ", shape);
    CHECK(name(recognise(drawn(400, 400, strokes, radius_for(seed))).kind) == "unknown");
  }
}
