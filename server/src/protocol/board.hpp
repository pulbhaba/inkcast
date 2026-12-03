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

enum class ShapeKind { rectangle, ellipse, diamond };

/** A clean shape, with the text written inside it if any. JSON `kind` is the shape kind. */
struct ShapeObject {
  ObjectId id;
  ShapeKind kind = ShapeKind::rectangle;
  Box box;
  std::optional<std::string> text;
  std::vector<RegionId> region_ids;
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

/** A line or arrow; an end is empty when it isn't attached to an object. */
struct Connection {
  ConnectionId id;
  ConnectionKind kind = ConnectionKind::arrow;
  std::optional<ObjectId> from;
  std::optional<ObjectId> to;
  std::vector<Point> points;
};

/** Every patch raises the revision by one; an empty board is revision 0. */
struct Board {
  std::int64_t revision = 0;
  std::vector<BoardObject> objects;
  std::vector<Connection> connections;
};

}  // namespace inkcast::protocol
