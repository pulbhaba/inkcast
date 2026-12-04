#include <algorithm>
#include <cmath>
#include <variant>
#include <vector>

#include <doctest/doctest.h>

#include "board/action_planner.hpp"
#include "interpret/local_interpreter.hpp"

namespace {

using namespace inkcast;
using protocol::Point;

/** Draws a pencil stroke `radius` pixels round into the mask and returns the box of its pixels. */
image::PixelBox draw(image::Mask& mask, const std::vector<Point>& points, double radius) {
  int left = mask.width;
  int top = mask.height;
  int right = 0;
  int bottom = 0;
  for (std::size_t i = 0; i + 1 < points.size(); ++i) {
    const Point a = points[i];
    const Point b = points[i + 1];
    const int steps = std::max(1, static_cast<int>(std::hypot(b.x - a.x, b.y - a.y)));
    for (int step = 0; step <= steps; ++step) {
      const double t = static_cast<double>(step) / steps;
      const double cx = a.x + (b.x - a.x) * t;
      const double cy = a.y + (b.y - a.y) * t;
      for (int y = static_cast<int>(cy - radius); y <= static_cast<int>(cy + radius); ++y) {
        for (int x = static_cast<int>(cx - radius); x <= static_cast<int>(cx + radius); ++x) {
          if (std::hypot(x - cx, y - cy) <= radius) {
            mask.bits[image::pixel_index(x, y, mask.width)] = 1;
            left = std::min(left, x);
            top = std::min(top, y);
            right = std::max(right, x);
            bottom = std::max(bottom, y);
          }
        }
      }
    }
  }
  return {left, top, right - left + 1, bottom - top + 1};
}

image::PixelBox enclosing(const image::PixelBox& a, const image::PixelBox& b) {
  const int x = std::min(a.x, b.x);
  const int y = std::min(a.y, b.y);
  return {x, y, std::max(a.right(), b.right()) - x, std::max(a.bottom(), b.bottom()) - y};
}

/** An arrow from `tail` to `tip`, as one region. */
image::PixelBox draw_arrow(image::Mask& mask, Point tail, Point tip) {
  const double length = std::hypot(tip.x - tail.x, tip.y - tail.y);
  const Point back{(tail.x - tip.x) / length * 24, (tail.y - tip.y) / length * 24};
  auto box = draw(mask, {tail, tip}, 2);
  box = enclosing(box, draw(mask, {tip, {tip.x + back.x - back.y * 0.6, tip.y + back.y + back.x * 0.6}}, 2));
  return enclosing(box, draw(mask, {tip, {tip.x + back.x + back.y * 0.6, tip.y + back.y - back.x * 0.6}}, 2));
}

const protocol::ConnectionAction& connection(const std::vector<protocol::AiAction>& actions, std::size_t i) {
  return std::get<protocol::ConnectionAction>(actions.at(i));
}

}  // namespace

TEST_CASE("without a model, shapes, lines and arrows are read from each region's own new ink") {
  image::Mask ink{800, 700, image::Bytes(800 * 700, 0)};
  std::vector<ink::Region> regions;
  const auto add = [&regions](image::PixelBox box) { regions.push_back({static_cast<int>(regions.size()) + 1, box, 0, {}, {}}); };
  // 1: a rectangle, and 2: an arrow from it to the object already on the board.
  add(draw(ink, {{100, 100}, {300, 102}, {301, 250}, {99, 249}, {100, 96}}, 2.5));
  add(draw_arrow(ink, {312, 175}, {508, 178}));
  // 3: a line touching nothing, 4: an arrow pointing left at nothing, 5: a diagonal line at nothing.
  add(draw(ink, {{100, 450}, {320, 452}}, 2));
  add(draw_arrow(ink, {700, 540}, {420, 545}));
  add(draw(ink, {{100, 560}, {300, 680}}, 2));
  // 6: an arrow from below the board's object down to nothing.
  add(draw_arrow(ink, {602, 240}, {600, 420}));
  protocol::Board board;
  board.objects.emplace_back(protocol::ShapeObject{.id = {"o1"}, .kind = protocol::ShapeKind::ellipse, .box = {520, 140, 150, 80},
                                                   .text = std::nullopt, .region_ids = {}});

  interpret::LocalInterpreter interpreter;
  const auto actions = interpreter.interpret({.marked_jpeg = {}, .regions = regions, .new_ink = ink, .board = board});
  REQUIRE(actions.size() == 6);
  CHECK(std::get<protocol::ShapeAction>(actions[0]).kind == protocol::ShapeKind::rectangle);

  const auto& arrow = connection(actions, 1);
  CHECK(arrow.kind == protocol::ConnectionKind::arrow);
  REQUIRE(arrow.from.has_value());
  CHECK(std::get<protocol::RegionEnd>(*arrow.from).region_id.value == "1");
  REQUIRE(arrow.to.has_value());
  CHECK(std::get<protocol::ObjectEnd>(*arrow.to).object_id.value == "o1");

  const auto& line = connection(actions, 2);
  CHECK(line.kind == protocol::ConnectionKind::line);
  CHECK_FALSE(line.from.has_value());
  CHECK_FALSE(line.to.has_value());

  // The planner would turn these round or lay them flat, so they stay ink.
  CHECK(std::holds_alternative<protocol::UncertainInkAction>(actions[3]));
  CHECK(std::holds_alternative<protocol::UncertainInkAction>(actions[4]));

  // The head end is `to`, which is free.
  const auto& downwards = connection(actions, 5);
  REQUIRE(downwards.from.has_value());
  CHECK(std::get<protocol::ObjectEnd>(*downwards.from).object_id.value == "o1");
  CHECK_FALSE(downwards.to.has_value());

  // Planned, the arrow runs from the new rectangle to the ellipse.
  const auto plan = board::ActionPlanner{}.plan(actions, regions, board);
  CHECK(plan.skipped.empty());
  const auto made = std::ranges::find_if(plan.ops, [](const protocol::BoardOp& op) {
    const auto* create = std::get_if<protocol::CreateConnectionOp>(&op);
    return create != nullptr && create->connection.kind == protocol::ConnectionKind::arrow && create->connection.to.has_value();
  });
  REQUIRE(made != plan.ops.end());
  const auto& planned = std::get<protocol::CreateConnectionOp>(*made).connection;
  CHECK(planned.to->value == "o1");
  CHECK(planned.points.at(0).x < planned.points.at(1).x);
}

TEST_CASE("a double-headed arrow and ink that is no shape stay ink") {
  image::Mask ink{400, 300, image::Bytes(400 * 300, 0)};
  std::vector<ink::Region> regions;
  auto both = draw_arrow(ink, {20, 60}, {300, 60});
  both = enclosing(both, draw(ink, {{20, 60}, {38, 46}}, 2));
  regions.push_back({1, enclosing(both, draw(ink, {{20, 60}, {38, 74}}, 2)), 0, {}, {}});
  regions.push_back({2, draw(ink, {{40, 260}, {70, 160}, {100, 260}, {130, 160}, {160, 260}}, 2), 0, {}, {}});
  interpret::LocalInterpreter interpreter;
  const auto actions = interpreter.interpret({.marked_jpeg = {}, .regions = regions, .new_ink = ink, .board = {}});
  REQUIRE(actions.size() == 2);
  CHECK(std::holds_alternative<protocol::UncertainInkAction>(actions[0]));
  CHECK(std::holds_alternative<protocol::UncertainInkAction>(actions[1]));
}

TEST_CASE("a region's own split ink is read, not its box cut from the page, so overlapping boxes don't mix") {
  // A rectangle with a label inside it: the label's box lies in the rectangle's, and the
  // rectangle's box holds the label's ink too.
  image::Mask page{400, 300, image::Bytes(400 * 300, 0)};
  image::Mask outline_only{400, 300, image::Bytes(400 * 300, 0)};
  const auto box = draw(outline_only, {{50, 50}, {300, 52}, {301, 230}, {49, 229}, {50, 46}}, 2.5);
  draw(page, {{50, 50}, {300, 52}, {301, 230}, {49, 229}, {50, 46}}, 2.5);
  const auto label = draw(page, {{120, 120}, {150, 160}, {180, 120}, {210, 160}}, 2);
  image::Mask own{box.width, box.height, image::Bytes(static_cast<std::size_t>(box.width) * box.height, 0)};
  for (int y = 0; y < box.height; ++y) {
    for (int x = 0; x < box.width; ++x) {
      own.bits[image::pixel_index(x, y, box.width)] = outline_only.bits[image::pixel_index(box.x + x, box.y + y, 400)];
    }
  }
  interpret::LocalInterpreter interpreter;
  const std::vector<ink::Region> cut{{1, box, 0, {}, {}}};
  const auto mixed = interpreter.interpret({.marked_jpeg = {}, .regions = cut, .new_ink = page, .board = {}});
  REQUIRE(mixed.size() == 1);
  CHECK(std::holds_alternative<protocol::UncertainInkAction>(mixed[0]));  // the label spoils the cut box

  const std::vector<ink::Region> split{{1, box, 0, own, {}}, {2, label, 0, {}, 1}};
  const auto actions = interpreter.interpret({.marked_jpeg = {}, .regions = split, .new_ink = page, .board = {}});
  REQUIRE(actions.size() == 2);
  REQUIRE(std::holds_alternative<protocol::ShapeAction>(actions[0]));
  CHECK(std::get<protocol::ShapeAction>(actions[0]).kind == protocol::ShapeKind::rectangle);
}
