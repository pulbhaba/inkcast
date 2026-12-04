#include <initializer_list>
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
                     .region_ids = ids({"1"})};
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
          ConnectionAction{.region_ids = ids({"1"}), .kind = ConnectionKind::arrow, .from = ObjectEnd{ObjectId{"o7"}}, .to = std::nullopt},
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
                           .to = RegionEnd{RegionId{"4"}}},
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
                                             .from = ObjectEnd{ObjectId{"o1"}}, .to = std::nullopt}},
                           {{1, {140, 100, 20, 190}, 200, {}, {}}}, board);
  REQUIRE(result.ops.size() == 1);
  const auto& connection = std::get<CreateConnectionOp>(result.ops[0]).connection;
  CHECK_FALSE(connection.to.has_value());
  CHECK(connection.points[0].x == doctest::Approx(150));
  CHECK(connection.points[0].y == doctest::Approx(300));
  CHECK(connection.points[1].x == doctest::Approx(150));
  CHECK(connection.points[1].y == doctest::Approx(100));
}
