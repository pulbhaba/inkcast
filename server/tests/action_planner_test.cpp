#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <doctest/doctest.h>

#include "board/action_planner.hpp"

namespace {

using namespace inkcast::protocol;
using inkcast::board::ActionPlanner;
using inkcast::board::Plan;
using inkcast::ink::Region;

std::vector<RegionId> ids(std::initializer_list<const char*> values) {
  std::vector<RegionId> result;
  for (const char* value : values) {
    result.push_back(RegionId{value});
  }
  return result;
}

Plan plan(const std::vector<AiAction>& actions, const std::vector<Region>& regions, const Board& board = {}) {
  return ActionPlanner{}.plan(actions, regions, board);
}

ShapeObject rectangle(const char* id, Box box, std::optional<std::string> text = std::nullopt) {
  return ShapeObject{.id = ObjectId{id}, .kind = ShapeKind::rectangle, .box = box, .text = std::move(text),
                     .region_ids = ids({"1"}), .rotation = 0};
}

/** A region whose own ink is these strokes, stamped with a round pen `radius` pixels across, in page pixels. */
Region inked(int number, const std::vector<std::vector<Point>>& strokes, double radius) {
  double left = 1e9;
  double top = 1e9;
  double right = 0;
  double bottom = 0;
  for (const auto& stroke : strokes) {
    for (const auto& p : stroke) {
      left = std::min(left, p.x);
      top = std::min(top, p.y);
      right = std::max(right, p.x);
      bottom = std::max(bottom, p.y);
    }
  }
  const int x0 = static_cast<int>(left - radius) - 1;
  const int y0 = static_cast<int>(top - radius) - 1;
  const int width = static_cast<int>(right + radius) + 2 - x0;
  const int height = static_cast<int>(bottom + radius) + 2 - y0;
  inkcast::image::Mask mask{width, height, inkcast::image::Bytes(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0)};
  for (const auto& stroke : strokes) {
    for (std::size_t i = 0; i + 1 < stroke.size(); ++i) {
      const Point a = stroke[i];
      const Point b = stroke[i + 1];
      const int steps = std::max(1, static_cast<int>(std::hypot(b.x - a.x, b.y - a.y) * 2));
      for (int step = 0; step <= steps; ++step) {
        const double cx = a.x + (b.x - a.x) * step / steps - x0;
        const double cy = a.y + (b.y - a.y) * step / steps - y0;
        for (int y = static_cast<int>(cy - radius) - 1; y <= static_cast<int>(cy + radius) + 1; ++y) {
          for (int x = static_cast<int>(cx - radius) - 1; x <= static_cast<int>(cx + radius) + 1; ++x) {
            if (x >= 0 && y >= 0 && x < width && y < height && std::hypot(x - cx, y - cy) <= radius) {
              mask.bits[inkcast::image::pixel_index(x, y, width)] = 1;
            }
          }
        }
      }
    }
  }
  int count = 0;
  for (const auto bit : mask.bits) {
    count += bit;
  }
  return {number, {x0, y0, width, height}, count, std::move(mask), {}};
}

/** The corners of a regular polygon round `centre`, closed back to the first, the first at `first_degrees` (y down). */
std::vector<Point> regular(Point centre, double radius, int corners, double first_degrees) {
  std::vector<Point> points;
  for (int i = 0; i <= corners; ++i) {
    const double angle = (first_degrees + 360.0 * i / corners) * std::numbers::pi / 180;
    points.push_back({centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)});
  }
  return points;
}

/** Whether each leg of the path runs straight across or straight down. */
bool orthogonal(const std::vector<Point>& points) {
  for (std::size_t i = 1; i < points.size(); ++i) {
    if (std::abs(points[i].x - points[i - 1].x) > 1e-6 && std::abs(points[i].y - points[i - 1].y) > 1e-6) {
      return false;
    }
  }
  return true;
}

void check_box(const Box& box, double x, double y, double width, double height) {
  CHECK(box.x == x);
  CHECK(box.y == y);
  CHECK(box.width == width);
  CHECK(box.height == height);
}

}  // namespace

TEST_CASE("a shape's box is its regions' bounds, and ids follow the board's") {
  Board board;
  board.objects.emplace_back(rectangle("o4", {0, 0, 10, 10}));
  const auto result = plan({ShapeAction{.region_ids = ids({"2", "3"}), .kind = ShapeKind::ellipse, .text = "DB"}},
                           {{2, {100, 50, 40, 30}, 500, {}, {}}, {3, {120, 70, 60, 50}, 500, {}, {}}}, board);
  REQUIRE(result.ops.size() == 1);
  CHECK(result.skipped.empty());
  const auto& shape = std::get<ShapeObject>(std::get<CreateObjectOp>(result.ops[0]).object);
  CHECK(shape.id.value == "o5");
  CHECK(shape.kind == ShapeKind::ellipse);
  check_box(shape.box, 100, 50, 80, 70);
  CHECK(shape.text == "DB");
  CHECK(shape.region_ids.size() == 2);
}

TEST_CASE("actions naming an unknown region or object, or a region already used, are skipped") {
  const std::vector<Region> regions{{1, {0, 0, 10, 10}, 50, {}, {}}};
  const auto result = plan(
      {
          UncertainInkAction{.region_ids = ids({"9"})},
          UncertainInkAction{.region_ids = ids({"1"})},
          TextAction{.region_ids = ids({"1"}), .text = "again"},
          ConnectionAction{.region_ids = ids({"1"}), .kind = ConnectionKind::arrow, .from = ObjectEnd{ObjectId{"o7"}}, .to = std::nullopt,
                           .route = ConnectionRoute::straight},
      },
      regions);
  REQUIRE(result.ops.size() == 1);
  CHECK(std::holds_alternative<InkObject>(std::get<CreateObjectOp>(result.ops[0]).object));
  CHECK(result.skipped.size() == 3);
}

TEST_CASE("uncertain ink becomes an ink object over its regions") {
  const auto result = plan({UncertainInkAction{.region_ids = ids({"1"})}}, {{1, {5, 6, 7, 8}, 30, {}, {}}});
  REQUIRE(result.ops.size() == 1);
  const auto& ink = std::get<InkObject>(std::get<CreateObjectOp>(result.ops[0]).object);
  CHECK(ink.id.value == "o1");
  check_box(ink.box, 5, 6, 7, 8);
}

TEST_CASE("text outside any shape is a text object") {
  const auto result = plan({TextAction{.region_ids = ids({"1"}), .text = "note"}}, {{1, {500, 500, 80, 20}, 300, {}, {}}});
  REQUIRE(result.ops.size() == 1);
  const auto& text = std::get<TextObject>(std::get<CreateObjectOp>(result.ops[0]).object);
  CHECK(text.text == "note");
  check_box(text.box, 500, 500, 80, 20);
}

TEST_CASE("text written inside an existing shape updates that shape") {
  Board board;
  board.objects.emplace_back(rectangle("o1", {100, 100, 300, 200}, "API"));
  const auto result = plan({TextAction{.region_ids = ids({"2"}), .text = "Gateway"}}, {{2, {200, 180, 80, 30}, 300, {}, {}}}, board);
  REQUIRE(result.ops.size() == 1);
  const auto& update = std::get<UpdateObjectOp>(result.ops[0]);
  CHECK(update.id.value == "o1");
  CHECK(update.changes.text == "API Gateway");
  REQUIRE(update.changes.region_ids.has_value());
  CHECK(update.changes.region_ids->size() == 2);
  CHECK_FALSE(update.changes.box.has_value());
}

TEST_CASE("text inside a shape drawn in the same answer goes into that shape") {
  const auto result = plan({TextAction{.region_ids = ids({"2"}), .text = "cache"},
                            ShapeAction{.region_ids = ids({"1"}), .kind = ShapeKind::diamond, .text = std::nullopt}},
                           {{1, {0, 0, 200, 200}, 900, {}, {}}, {2, {60, 90, 80, 20}, 200, {}, {}}});
  REQUIRE(result.ops.size() == 1);
  const auto& shape = std::get<ShapeObject>(std::get<CreateObjectOp>(result.ops[0]).object);
  CHECK(shape.text == "cache");
  CHECK(shape.region_ids.size() == 2);
}

TEST_CASE("a connection's ends snap to the edges of the objects it names") {
  Board board;
  board.objects.emplace_back(rectangle("o1", {100, 100, 100, 100}));
  const auto result = plan(
      {
          ShapeAction{.region_ids = ids({"4"}), .kind = ShapeKind::ellipse, .text = std::nullopt},
          ConnectionAction{.region_ids = ids({"5"}), .kind = ConnectionKind::arrow, .from = ObjectEnd{ObjectId{"o1"}},
                           .to = RegionEnd{RegionId{"4"}}, .route = ConnectionRoute::straight},
      },
      {{4, {400, 100, 100, 100}, 900, {}, {}}, {5, {205, 140, 190, 20}, 200, {}, {}}}, board);
  REQUIRE(result.ops.size() == 2);
  const auto& connection = std::get<CreateConnectionOp>(result.ops[1]).connection;
  CHECK(connection.id.value == "c1");
  CHECK(connection.from->value == "o1");
  CHECK(connection.to->value == "o2");
  REQUIRE(connection.points.size() == 2);
  CHECK(connection.points[0].x == doctest::Approx(200));
  CHECK(connection.points[0].y == doctest::Approx(150));
  CHECK(connection.points[1].x == doctest::Approx(400));
  CHECK(connection.points[1].y == doctest::Approx(150));
}

TEST_CASE("a connection drawn toward its `from` object runs from that object, and a free end stays on the ink") {
  Board board;
  board.objects.emplace_back(rectangle("o1", {100, 300, 100, 100}));
  const auto result = plan({ConnectionAction{.region_ids = ids({"1"}), .kind = ConnectionKind::line,
                                             .from = ObjectEnd{ObjectId{"o1"}}, .to = std::nullopt,
                                             .route = ConnectionRoute::straight}},
                           {{1, {140, 100, 20, 190}, 200, {}, {}}}, board);
  REQUIRE(result.ops.size() == 1);
  const auto& connection = std::get<CreateConnectionOp>(result.ops[0]).connection;
  CHECK_FALSE(connection.to.has_value());
  CHECK(connection.points[0].x == doctest::Approx(150));
  CHECK(connection.points[0].y == doctest::Approx(300));
  CHECK(connection.points[1].x == doctest::Approx(150));
  CHECK(connection.points[1].y == doctest::Approx(100));
}

TEST_CASE("a turned triangle takes its box and turn from its ink, and a shape its ink doesn't show stays upright") {
  const auto triangle = inked(1, {regular({200, 200}, 100, 3, -90 + 40)}, 2);
  const auto diamond = inked(2, {regular({500, 200}, 80, 4, 0)}, 2);
  const auto result = plan({ShapeAction{.region_ids = ids({"1"}), .kind = ShapeKind::triangle, .text = std::nullopt},
                            ShapeAction{.region_ids = ids({"2"}), .kind = ShapeKind::hexagon, .text = std::nullopt}},
                           {triangle, diamond});
  REQUIRE(result.ops.size() == 2);
  const auto& turned = std::get<ShapeObject>(std::get<CreateObjectOp>(result.ops[0]).object);
  CHECK(turned.kind == ShapeKind::triangle);
  // An equilateral triangle looks the same every third of a turn.
  const double apart = std::fmod(std::abs(turned.rotation - 40) + 360, 120);
  CHECK(std::min(apart, 120 - apart) < 4);
  CHECK(turned.box.width == doctest::Approx(173).epsilon(0.08));
  CHECK(turned.box.height == doctest::Approx(150).epsilon(0.08));
  // The ink reads as a diamond, so the hexagon the action names fills the ink's box, upright.
  const auto& upright = std::get<ShapeObject>(std::get<CreateObjectOp>(result.ops[1]).object);
  CHECK(upright.rotation == 0);
  check_box(upright.box, diamond.box.x, diamond.box.y, diamond.box.width, diamond.box.height);
}

TEST_CASE("a connection's end meets a turned polygon's outline where it is turned") {
  Board board;
  board.objects.emplace_back(ShapeObject{.id = ObjectId{"o1"}, .kind = ShapeKind::triangle, .box = {0, 0, 100, 100}, .text = std::nullopt,
                                         .region_ids = ids({"1"}), .rotation = 90});
  board.objects.emplace_back(ShapeObject{.id = ObjectId{"o2"}, .kind = ShapeKind::triangle, .box = {0, 200, 100, 100},
                                         .text = std::nullopt, .region_ids = ids({"2"}), .rotation = 0});
  const auto result = plan({ConnectionAction{.region_ids = ids({"3"}), .kind = ConnectionKind::line, .from = ObjectEnd{ObjectId{"o1"}},
                                             .to = std::nullopt, .route = ConnectionRoute::straight},
                            ConnectionAction{.region_ids = ids({"4"}), .kind = ConnectionKind::line, .from = ObjectEnd{ObjectId{"o2"}},
                                             .to = std::nullopt, .route = ConnectionRoute::straight}},
                           {{3, {120, 45, 200, 10}, 200, {}, {}}, {4, {120, 245, 200, 10}, 200, {}, {}}}, board);
  REQUIRE(result.ops.size() == 2);
  // Turned a quarter clockwise, the apex points right, at the middle of the box's right side...
  const auto& to_apex = std::get<CreateConnectionOp>(result.ops[0]).connection;
  CHECK(to_apex.points[0].x == doctest::Approx(100));
  CHECK(to_apex.points[0].y == doctest::Approx(50));
  // ...while upright, a ray to the right from the middle meets the right side halfway down it.
  const auto& to_side = std::get<CreateConnectionOp>(result.ops[1]).connection;
  CHECK(to_side.points[0].x == doctest::Approx(75));
  CHECK(to_side.points[0].y == doctest::Approx(250));
}

TEST_CASE("an elbow runs its legs across and down between the sides of the objects it joins") {
  Board board;
  board.objects.emplace_back(rectangle("o1", {100, 100, 100, 60}));
  board.objects.emplace_back(rectangle("o2", {400, 300, 120, 80}));
  SUBCASE("as drawn, leaving the first box downwards and coming into the second from the left") {
    const auto elbow = inked(5, {{{150, 165}, {150, 340}, {395, 340}}, {{395, 340}, {375, 328}}, {{395, 340}, {375, 352}}}, 2);
    const auto result = plan({ConnectionAction{.region_ids = ids({"5"}), .kind = ConnectionKind::arrow, .from = ObjectEnd{ObjectId{"o1"}},
                                               .to = ObjectEnd{ObjectId{"o2"}}, .route = ConnectionRoute::elbow}},
                             {elbow}, board);
    REQUIRE(result.ops.size() == 1);
    const auto& connection = std::get<CreateConnectionOp>(result.ops[0]).connection;
    CHECK(connection.route == ConnectionRoute::elbow);
    REQUIRE(connection.points.size() == 3);
    CHECK(orthogonal(connection.points));
    CHECK(connection.points[0].x == doctest::Approx(150));
    CHECK(connection.points[0].y == doctest::Approx(160));
    CHECK(connection.points[1].x == doctest::Approx(150));
    CHECK(connection.points[1].y == doctest::Approx(340));
    CHECK(connection.points[2].x == doctest::Approx(400));
    CHECK(connection.points[2].y == doctest::Approx(340));
  }
  SUBCASE("with no ink to follow, in three legs from side to side, turning halfway") {
    const auto result = plan({ConnectionAction{.region_ids = ids({"5"}), .kind = ConnectionKind::line, .from = ObjectEnd{ObjectId{"o1"}},
                                               .to = ObjectEnd{ObjectId{"o2"}}, .route = ConnectionRoute::elbow}},
                             {{5, {205, 130, 190, 210}, 300, {}, {}}}, board);
    REQUIRE(result.ops.size() == 1);
    const auto& connection = std::get<CreateConnectionOp>(result.ops[0]).connection;
    REQUIRE(connection.points.size() == 4);
    CHECK(orthogonal(connection.points));
    CHECK(connection.points[0].x == doctest::Approx(200));
    CHECK(connection.points[0].y == doctest::Approx(130));
    CHECK(connection.points[1].x == doctest::Approx(300));
    CHECK(connection.points[2].y == doctest::Approx(340));
    CHECK(connection.points[3].x == doctest::Approx(400));
    CHECK(connection.points[3].y == doctest::Approx(340));
  }
}

TEST_CASE("a curved connection follows its stroke, its joined end on the object's outline") {
  Board board;
  board.objects.emplace_back(ShapeObject{.id = ObjectId{"o1"}, .kind = ShapeKind::ellipse, .box = {0, 260, 80, 80}, .text = std::nullopt,
                                         .region_ids = ids({"1"}), .rotation = 0});
  // An arc bending 50 degrees, from beside the ellipse round over to the right.
  std::vector<Point> arc;
  const double r = 150 / std::sin(25 * std::numbers::pi / 180);
  for (int i = 0; i <= 50; ++i) {
    const double angle = (-115 + i) * std::numbers::pi / 180;
    arc.push_back({240 + r * std::cos(angle), 300 + r * std::cos(25 * std::numbers::pi / 180) + r * std::sin(angle)});
  }
  const auto result = plan({ConnectionAction{.region_ids = ids({"2"}), .kind = ConnectionKind::line, .from = ObjectEnd{ObjectId{"o1"}},
                                             .to = std::nullopt, .route = ConnectionRoute::curved}},
                           {inked(2, {arc}, 2)}, board);
  REQUIRE(result.ops.size() == 1);
  const auto& connection = std::get<CreateConnectionOp>(result.ops[0]).connection;
  CHECK(connection.route == ConnectionRoute::curved);
  REQUIRE(connection.points.size() == 5);
  // The first point is on the ellipse, the middle one at the top of the arc, the last at its free end.
  CHECK(std::hypot(connection.points[0].x - 40, connection.points[0].y - 300) == doctest::Approx(40).epsilon(0.02));
  CHECK(connection.points[2].x == doctest::Approx(240).epsilon(0.02));
  CHECK(connection.points[2].y == doctest::Approx(300 - r * (1 - std::cos(25 * std::numbers::pi / 180))).epsilon(0.03));
  CHECK(connection.points[4].x == doctest::Approx(390).epsilon(0.02));
}
