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

Canvas drawn(int width, int height, const std::vector<Path>& strokes, double radius) {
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
  Path stroke;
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

TEST_CASE("a triangle drawn in one stroke is a triangle") {
  const Path triangle{{160, 20}, {300, 220}, {20, 220}, {160, 20}};
  const auto found = recognise(drawn(320, 240, {triangle}, 2));
  CHECK(name(found.kind) == "triangle");
  CHECK(std::abs(found.rotation_degrees) < 3);
  CHECK(distance(found.centre, {160, 120}) < 6);
  // The inside of a sharp corner stops short of it by more than half the pen's width.
  CHECK(std::abs(found.width - 280) < 20);
  CHECK(std::abs(found.height - 200) < 20);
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

TEST_CASE("handwriting, scribbles, curves bending far and crowded ink are unknown") {
  Random random(7);
  SUBCASE("a joined-up word") {
    Path word;
    for (double t = 0; t < 7 * 2 * std::numbers::pi; t += 0.2) {
      word.push_back({20 + 9 * t - 14 * std::sin(t), 60 - 22 * std::cos(t) + random.symmetric(1)});
    }
    CHECK(name(recognise(drawn(460, 110, {word}, 2)).kind) == "unknown");
  }
  SUBCASE("letters") {
    const std::vector<Path> letters{{{20, 120}, {45, 20}, {70, 120}}, {{32, 75}, {58, 75}},
                                      {{100, 120}, {100, 20}, {140, 30}, {140, 65}, {100, 70}},
                                      {{180, 20}, {180, 120}}};
    CHECK(name(recognise(drawn(220, 140, letters, 2.5)).kind) == "unknown");
  }
  SUBCASE("a zigzag") {
    Path zigzag;
    for (int i = 0; i <= 8; ++i) {
      zigzag.push_back({20.0 + 45 * i, i % 2 == 0 ? 30.0 : 110.0});
    }
    CHECK(name(recognise(drawn(400, 140, {zigzag}, 2)).kind) == "unknown");
  }
  SUBCASE("a gentle zigzag along a line") {
    Path zigzag;
    for (int i = 0; i <= 10; ++i) {
      zigzag.push_back({20.0 + 36 * i, i % 2 == 0 ? 40.0 : 64.0});
    }
    CHECK(name(recognise(drawn(400, 100, {zigzag}, 2)).kind) == "unknown");
  }
  SUBCASE("a half circle, though a shallow arc is a curve") {
    CHECK(name(recognise(drawn(400, 240, {hand_arc({200, 30}, 170, 170, 0, 180, random, {})}, 2)).kind) == "unknown");
    CHECK(name(recognise(drawn(400, 200, {hand_arc({200, 400}, 360, 360, 240, 60, random, {.wave = 1})}, 2)).kind) == "curve");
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
    const std::vector<Path> letters{{{100, 150}, {120, 70}, {140, 150}}, {{108, 120}, {132, 120}},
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

  SUBCASE("a single dot") {
    Canvas canvas{.width = 40, .height = 40};
    canvas.dot({20, 20}, 4);
    CHECK(name(recognise(canvas).kind) == "unknown");
  }
  SUBCASE("a line with a hook at one end") {
    const Path hook{{20, 60}, {300, 60}, {300, 30}, {280, 20}};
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
    const auto strokes = heads == 0 ? std::vector<Path>{hand_line(tail, tip, random, hand)}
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
    std::vector<Path> strokes;
    const auto shape = seed % 3;
    if (shape == 0) {
      // A scribble: a few strokes between random points, each turning sharply.
      Path scribble{{50 + random.next() * 300, 50 + random.next() * 300}};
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
      Path word;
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

namespace {

/** How far apart two turns are, in degrees, for a shape that looks the same turned by `period`. */
double turn_apart(double a, double b, double period) {
  const double apart = std::fmod(std::abs(a - b), period);
  return std::min(apart, period - apart);
}

}  // namespace

TEST_CASE("hand-drawn triangles, pentagons, hexagons and stars at any turn are read as drawn, turned as drawn") {
  const std::vector<std::string> kinds{"triangle", "pentagon", "hexagon", "star"};
  std::vector<int> unknown(kinds.size(), 0);
  for (std::uint64_t seed = 1; seed <= 160; ++seed) {
    Random random(seed);
    const auto k = static_cast<std::size_t>(seed % 4);
    const double turn = random.next() * 360;
    const double radius = 40 + random.next() * 200;
    const Point centre{radius + 30, radius + 30};
    const Hand hand{.wave = 1 + radius / 120, .jitter = 0.6, .overshoot = seed % 3 == 0 ? 0 : radius / 20};
    std::vector<Path> strokes;
    double period = 360;
    if (k == 0) {
      strokes = hand_polygon(regular_corners(centre, radius, 3, -90 + turn), random, hand);
      period = 120;
    } else if (k == 1) {
      strokes = hand_polygon(regular_corners(centre, radius, 5, -90 + turn), random, hand);
      period = 72;
    } else if (k == 2) {
      strokes = hand_polygon(regular_corners(centre, radius, 6, turn), random, hand);
      period = 60;
    } else {
      period = 72;
      if (seed % 8 == 3) {
        // A pentagram in one stroke, each line crossing two others.
        const auto points = regular_corners(centre, radius, 5, -90 + turn);
        strokes.push_back(hand_path({points[0], points[2], points[4], points[1], points[3], points[0]}, random, hand));
      } else {
        strokes = hand_polygon(star_corners(centre, radius, 0.36 + random.next() * 0.1, -90 + turn), random,
                               {.wave = hand.wave / 2, .jitter = hand.jitter, .overshoot = hand.overshoot / 3});
      }
    }
    const int side = static_cast<int>(2 * radius) + 60;
    INFO("seed ", seed, ", ", kinds[k], ", radius ", radius, ", turn ", turn);
    const auto found = recognise(drawn(side, side, strokes, radius_for(seed)));
    if (found.kind == Kind::unknown) {
      ++unknown[k];
      continue;
    }
    REQUIRE(name(found.kind) == kinds[k]);
    CHECK(turn_apart(found.rotation_degrees, turn, period) < 6);
    // The centre of the shape's box: a triangle's lies a quarter of its radius toward its apex from
    // its own centre, and a pentagon's or star's a little under a tenth.
    const double toward_apex = k == 0 ? 0.25 : k == 2 ? 0 : (1 - std::cos(std::numbers::pi / 5)) / 2;
    const Point box_centre = turned({centre.x, centre.y - toward_apex * radius}, centre, found.rotation_degrees);
    CHECK(distance(found.centre, box_centre) < 0.12 * radius + 3);
  }
  for (std::size_t k = 0; k < kinds.size(); ++k) {
    MESSAGE(kinds[k], ": ", unknown[k], " of 40 unknown");
    CHECK(unknown[k] <= 4);
  }
}

TEST_CASE("a pentagram drawn as five separate lines is a star") {
  Random random(11);
  const auto points = regular_corners({160, 160}, 140, 5, -70);
  std::vector<Path> lines;
  for (int i = 0; i < 5; ++i) {
    lines.push_back(hand_line(points[static_cast<std::size_t>(2 * i % 5)], points[static_cast<std::size_t>((2 * i + 2) % 5)],
                              random, {.wave = 1.5, .overshoot = 4}));
  }
  const auto found = recognise(drawn(320, 320, lines, 2));
  CHECK(name(found.kind) == "star");
  CHECK(turn_apart(found.rotation_degrees, 20, 72) < 6);
}

TEST_CASE("rectangles, ellipses and diamonds of any proportion are never read as another kind") {
  int unknown = 0;
  for (std::uint64_t seed = 1; seed <= 120; ++seed) {
    Random random(seed * 7919);
    const auto shape = seed % 3;
    const double size = 50 + random.next() * 400;
    const double aspect = 0.45 + random.next() * 1.1;
    const Point corner{20, 20};
    const Point far{20 + size, 20 + size * aspect};
    std::vector<Path> strokes;
    if (shape == 0) {
      strokes = hand_rectangle(corner, far, random.symmetric(6), random,
                               {.wave = 1 + size / 150, .jitter = 0.6, .overshoot = seed % 2 == 0 ? 0 : size / 25});
    } else if (shape == 1) {
      strokes.push_back(hand_arc({20 + size / 2, 20 + size * aspect / 2}, size / 2, size * aspect / 2, random.next() * 360,
                                 seed % 2 == 0 ? 354 : 375, random, {.wave = 1 + size / 200}));
    } else {
      strokes = hand_diamond(corner, far, random, {.wave = 1 + size / 200, .overshoot = size / 30});
    }
    const auto expected = shape == 0 ? "rectangle" : shape == 1 ? "ellipse" : "diamond";
    INFO("seed ", seed, ", ", expected, ", size ", size, ", aspect ", aspect);
    const auto found = recognise(drawn(static_cast<int>(size) + 40, static_cast<int>(size * aspect) + 40, strokes, radius_for(seed)));
    if (found.kind == Kind::unknown) {
      ++unknown;
      continue;
    }
    CHECK(name(found.kind) == expected);
  }
  MESSAGE(unknown, " of 120 unknown");
  CHECK(unknown <= 6);
}

TEST_CASE("rectangles and ellipses turned further than the tilt allows are never read as a polygon") {
  int read = 0;
  for (std::uint64_t seed = 1; seed <= 60; ++seed) {
    Random random(seed * 104729);
    const double tilt = (12 + random.next() * 30) * (seed % 4 < 2 ? 1 : -1);
    const double size = 80 + random.next() * 300;
    const double aspect = 0.45 + random.next() * 0.45;
    const Point centre{size / 2 + 40, size / 2 + 40};
    std::vector<Path> strokes;
    if (seed % 2 == 0) {
      strokes = hand_rectangle({centre.x - size / 2, centre.y - size * aspect / 2}, {centre.x + size / 2, centre.y + size * aspect / 2},
                               tilt, random, {.wave = 1 + size / 150, .jitter = 0.6, .overshoot = size / 30});
    } else {
      auto ellipse = hand_arc(centre, size / 2, size * aspect / 2, random.next() * 360, 365, random, {.wave = 1 + size / 200});
      for (auto& point : ellipse) {
        point = turned(point, centre, tilt);
      }
      strokes.push_back(ellipse);
    }
    INFO("seed ", seed, ", ", seed % 2 == 0 ? "rectangle" : "ellipse", ", tilt ", tilt, ", aspect ", aspect);
    const auto found = recognise(drawn(static_cast<int>(size) + 80, static_cast<int>(size) + 80, strokes, radius_for(seed)));
    CHECK(outline(found.kind).empty());
    read += found.kind == Kind::unknown ? 0 : 1;
  }
  MESSAGE(read, " of 60 read as an upright kind");
}

TEST_CASE("curves bending one way are curves, with any heads at their ends") {
  int unknown = 0;
  for (std::uint64_t seed = 1; seed <= 60; ++seed) {
    Random random(seed);
    const auto heads = seed % 3;  // none, at the end, or at both ends
    const double bend = heads == 0 ? 32 + random.next() * 26 : 32 + random.next() * 70;
    const double chord = 120 + random.next() * 300;
    const double r = chord / 2 / std::sin(bend / 2 * std::numbers::pi / 180);
    const double facing = random.next() * 360;
    const Point centre{250 - r * std::cos(facing * std::numbers::pi / 180), 250 - r * std::sin(facing * std::numbers::pi / 180)};
    // The arc is centred on `facing`, its middle nearest the canvas's centre.
    auto stroke = hand_arc(centre, r, r, facing - bend / 2, bend, random, {.wave = 1 + chord / 300});
    std::vector<Path> strokes{stroke};
    const double head = 16 + random.next() * 14;
    if (heads >= 1) {
      const auto barbs = hand_barbs(stroke.back(), stroke[stroke.size() - 3], head, 30, random, {});
      strokes.insert(strokes.end(), barbs.begin(), barbs.end());
    }
    if (heads == 2) {
      const auto barbs = hand_barbs(stroke.front(), stroke[2], head, 30, random, {});
      strokes.insert(strokes.end(), barbs.begin(), barbs.end());
    }
    INFO("seed ", seed, ", bend ", bend, ", chord ", chord, ", heads ", heads);
    const auto found = recognise(drawn(500, 500, strokes, radius_for(seed)));
    if (found.kind == Kind::unknown) {
      ++unknown;
      continue;
    }
    REQUIRE(name(found.kind) == "curve");
    REQUIRE(found.path.size() == 5);
    const bool forwards = distance(found.start, stroke.front()) < distance(found.start, stroke.back());
    CHECK(distance(forwards ? found.start : found.end, stroke.front()) < 14);
    CHECK(distance(forwards ? found.end : found.start, stroke.back()) < 14);
    const Point middle{centre.x + r * std::cos(facing * std::numbers::pi / 180), centre.y + r * std::sin(facing * std::numbers::pi / 180)};
    CHECK(distance(found.path[2], middle) < 10);
    CHECK(static_cast<std::uint64_t>(found.head_at_start) + static_cast<std::uint64_t>(found.head_at_end) == heads);
    if (heads == 1) {
      CHECK((forwards ? found.head_at_end : found.head_at_start));
    }
  }
  MESSAGE(unknown, " of 60 unknown");
  CHECK(unknown <= 4);
}

TEST_CASE("elbows with one or two right-angled corners are elbows, with any heads at their ends") {
  int unknown = 0;
  for (std::uint64_t seed = 1; seed <= 60; ++seed) {
    Random random(seed);
    const auto heads = seed % 3;
    const bool two_corners = seed % 2 == 0;
    const double across = (100 + random.next() * 300) * (random.next() < 0.5 ? -1 : 1);
    const double down = (80 + random.next() * 300) * (random.next() < 0.5 ? -1 : 1);
    const bool first_across = random.next() < 0.5;
    const Point from{250 - across / 2, 250 - down / 2};
    const Point to{250 + across / 2, 250 + down / 2};
    std::vector<Point> corners{from};
    if (two_corners) {
      const double t = 0.3 + random.next() * 0.4;
      corners.push_back(first_across ? Point{from.x + across * t, from.y} : Point{from.x, from.y + down * t});
      corners.push_back(first_across ? Point{from.x + across * t, to.y} : Point{to.x, from.y + down * t});
    } else {
      corners.push_back(first_across ? Point{to.x, from.y} : Point{from.x, to.y});
    }
    corners.push_back(to);
    const auto stroke = hand_path(corners, random, {.wave = 1 + std::abs(across + down) / 400, .jitter = 0.6});
    std::vector<Path> strokes{stroke};
    const double head = 16 + random.next() * 14;
    if (heads >= 1) {
      const auto barbs = hand_barbs(to, corners[corners.size() - 2], head, 25 + random.next() * 15, random, {});
      strokes.insert(strokes.end(), barbs.begin(), barbs.end());
    }
    if (heads == 2) {
      const auto barbs = hand_barbs(from, corners[1], head, 25 + random.next() * 15, random, {});
      strokes.insert(strokes.end(), barbs.begin(), barbs.end());
    }
    INFO("seed ", seed, ", corners ", corners.size() - 2, ", heads ", heads, ", across ", across, ", down ", down);
    const auto found = recognise(drawn(500, 500, strokes, radius_for(seed)));
    if (found.kind == Kind::unknown) {
      ++unknown;
      continue;
    }
    REQUIRE(name(found.kind) == "elbow");
    CHECK(found.path.size() == corners.size());
    const bool forwards = distance(found.start, from) < distance(found.start, to);
    CHECK(distance(forwards ? found.start : found.end, from) < 14);
    CHECK(distance(forwards ? found.end : found.start, to) < 14);
    CHECK(static_cast<std::uint64_t>(found.head_at_start) + static_cast<std::uint64_t>(found.head_at_end) == heads);
    if (heads == 1) {
      CHECK((forwards ? found.head_at_end : found.head_at_start));
    }
  }
  MESSAGE(unknown, " of 60 unknown");
  CHECK(unknown <= 4);
}

TEST_CASE("strokes that bend both ways, or sharply off the axes, are unknown") {
  Random random(17);
  SUBCASE("an S") {
    auto s = hand_arc({140, 120}, 90, 90, 90, 90, random, {.wave = 1});
    const auto second = hand_arc({320, 120}, 90, 90, 180, -90, random, {.wave = 1});
    s.insert(s.end(), second.begin(), second.end());
    CHECK(name(recognise(drawn(460, 260, {s}, 2)).kind) == "unknown");
  }
  SUBCASE("a sharp bend that isn't a right angle") {
    CHECK(name(recognise(drawn(400, 300, {hand_path({{20, 280}, {200, 20}, {380, 280}}, random, {.wave = 1})}, 2)).kind) ==
          "unknown");
  }
  SUBCASE("a right angle on a slant") {
    CHECK(name(recognise(drawn(400, 400, {hand_path({{20, 200}, {200, 20}, {380, 200}}, random, {.wave = 1})}, 2)).kind) ==
          "unknown");
  }
  SUBCASE("a staircase of three corners") {
    const std::vector<Point> steps{{20, 20}, {140, 20}, {140, 140}, {260, 140}, {260, 260}};
    CHECK(name(recognise(drawn(300, 300, {hand_path(steps, random, {.wave = 1})}, 2)).kind) == "unknown");
  }
}
