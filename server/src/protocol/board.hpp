#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "protocol/ids.hpp"

namespace inkcast::protocol {

/** Page coordinates, in pixels of the flattened page. */
struct Point {
  double x = 0;
  double y = 0;
};

struct Box {
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
};

/**
 * A triangle, pentagon, hexagon or star fills its box the way `sketch::outline` lays it out: the
 * triangle's apex at the top middle, the pentagon and star regular and point up, the hexagon regular
 * with a flat top, each stretched to the box.
 */
enum class ShapeKind { rectangle, ellipse, diamond, triangle, pentagon, hexagon, star };

/** A clean shape, with the text written inside it if any. JSON `kind` is the shape kind. */
struct ShapeObject {
  ObjectId id;
  ShapeKind kind = ShapeKind::rectangle;
  /** The shape's box before it is turned. */
  Box box;
  std::optional<std::string> text;
  std::vector<RegionId> region_ids;
  /** How far the shape is turned clockwise about its box's centre, in degrees. JSON `rotation`, left out when 0. */
  double rotation = 0;
};

/** Text written outside any shape. JSON `kind` is "text". */
struct TextObject {
  ObjectId id;
  Box box;
  std::string text;
  std::vector<RegionId> region_ids;
};

/** Ink the model wasn't sure about: shown as the original pixels with a "check this" outline. JSON `kind` is "ink". */
struct InkObject {
  ObjectId id;
  Box box;
  std::vector<RegionId> region_ids;
};

using BoardObject = std::variant<ShapeObject, TextObject, InkObject>;

enum class ConnectionKind { arrow, line };

/**
 * How a connection runs between its ends: straight, curved along the stroke as drawn, or as an
 * elbow whose legs run across and down the page.
 */
enum class ConnectionRoute { straight, curved, elbow };

/**
 * A line or arrow; an end is empty when it isn't attached to an object. A straight one has two
 * points; a curved one passes through its points, smoothly, and an elbow turns a right angle at
 * each point between its ends.
 */
struct Connection {
  ConnectionId id;
  ConnectionKind kind = ConnectionKind::arrow;
  std::optional<ObjectId> from;
  std::optional<ObjectId> to;
  std::vector<Point> points;
  /** JSON `route`, left out when straight. */
  ConnectionRoute route = ConnectionRoute::straight;
};

/** Every patch raises the revision by one; an empty board is revision 0. */
struct Board {
  std::int64_t revision = 0;
  std::vector<BoardObject> objects;
  std::vector<Connection> connections;
};

}  // namespace inkcast::protocol
