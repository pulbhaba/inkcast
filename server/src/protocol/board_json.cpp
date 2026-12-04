#include <array>
#include <string_view>
#include <variant>

#include "protocol/json_codec.hpp"

namespace inkcast::protocol {

// Geometry

void to_json(Json& json, const Point& point) { json = Json{{"x", point.x}, {"y", point.y}}; }
void from_json(const Json& json, Point& point) {
  point = read_object(json, "point", [](ObjectReader& r) { return Point{.x = r.number("x"), .y = r.number("y")}; });
}

void to_json(Json& json, const Box& box) {
  json = Json{{"x", box.x}, {"y", box.y}, {"width", box.width}, {"height", box.height}};
}
void from_json(const Json& json, Box& box) {
  box = read_object(json, "box", [](ObjectReader& r) {
    return Box{.x = r.number("x"), .y = r.number("y"), .width = r.number("width"), .height = r.number("height")};
  });
}

// Kinds

constexpr std::string_view enum_name(ShapeKind kind) {
  switch (kind) {
    case ShapeKind::rectangle: return "rectangle";
    case ShapeKind::ellipse: return "ellipse";
    case ShapeKind::diamond: return "diamond";
    case ShapeKind::triangle: return "triangle";
    case ShapeKind::pentagon: return "pentagon";
    case ShapeKind::hexagon: return "hexagon";
    case ShapeKind::star: return "star";
  }
  return {};
}
constexpr std::array shape_kinds{ShapeKind::rectangle, ShapeKind::ellipse,  ShapeKind::diamond, ShapeKind::triangle,
                                 ShapeKind::pentagon,  ShapeKind::hexagon, ShapeKind::star};
void to_json(Json& json, const ShapeKind& kind) { json = enum_name(kind); }
void from_json(const Json& json, ShapeKind& kind) { kind = enum_from_json(json, shape_kinds, "board object kind"); }

constexpr std::string_view enum_name(ConnectionKind kind) {
  switch (kind) {
    case ConnectionKind::arrow: return "arrow";
    case ConnectionKind::line: return "line";
  }
  return {};
}
constexpr std::array connection_kinds{ConnectionKind::arrow, ConnectionKind::line};
void to_json(Json& json, const ConnectionKind& kind) { json = enum_name(kind); }
void from_json(const Json& json, ConnectionKind& kind) { kind = enum_from_json(json, connection_kinds, "connection kind"); }

constexpr std::string_view enum_name(ConnectionRoute route) {
  switch (route) {
    case ConnectionRoute::straight: return "straight";
    case ConnectionRoute::curved: return "curved";
    case ConnectionRoute::elbow: return "elbow";
  }
  return {};
}
constexpr std::array connection_routes{ConnectionRoute::straight, ConnectionRoute::curved, ConnectionRoute::elbow};
void to_json(Json& json, const ConnectionRoute& route) { json = enum_name(route); }
void from_json(const Json& json, ConnectionRoute& route) { route = enum_from_json(json, connection_routes, "connection route"); }

// Board objects. Each one's `kind` names it: a shape kind, "text" or "ink".

// An upright shape leaves out `rotation`, so boards written before shapes could turn read the same.
void to_json(Json& json, const ShapeObject& object) {
  json = Json{{"id", object.id}, {"kind", object.kind}, {"box", object.box}, {"text", nullable_json(object.text)},
              {"regionIds", object.region_ids}};
  if (object.rotation != 0) {
    json["rotation"] = object.rotation;
  }
}
void from_json(const Json& json, ShapeObject& object) {
  object = read_object(json, "shape object", [](ObjectReader& r) {
    return ShapeObject{.id = r.get<ObjectId>("id"), .kind = r.get<ShapeKind>("kind"), .box = r.get<Box>("box"),
                       .text = r.nullable<std::string>("text"), .region_ids = r.list<RegionId>("regionIds", 1),
                       .rotation = r.optional_number("rotation").value_or(0)};
  });
}

void to_json(Json& json, const TextObject& object) {
  json = Json{{"id", object.id}, {"kind", "text"}, {"box", object.box}, {"text", object.text},
              {"regionIds", object.region_ids}};
}
void from_json(const Json& json, TextObject& object) {
  object = read_object(json, "text object", [](ObjectReader& r) {
    r.expect("kind", "text");
    return TextObject{.id = r.get<ObjectId>("id"), .box = r.get<Box>("box"), .text = r.text("text"),
                      .region_ids = r.list<RegionId>("regionIds", 1)};
  });
}

void to_json(Json& json, const InkObject& object) {
  json = Json{{"id", object.id}, {"kind", "ink"}, {"box", object.box}, {"regionIds", object.region_ids}};
}
void from_json(const Json& json, InkObject& object) {
  object = read_object(json, "ink object", [](ObjectReader& r) {
    r.expect("kind", "ink");
    return InkObject{.id = r.get<ObjectId>("id"), .box = r.get<Box>("box"), .region_ids = r.list<RegionId>("regionIds", 1)};
  });
}

void to_json(Json& json, const BoardObject& object) {
  std::visit([&json](const auto& alternative) { json = alternative; }, object);
}
void from_json(const Json& json, BoardObject& object) {
  const auto kind = json.is_object() && json.contains("kind") ? json["kind"] : Json();
  if (kind == "text") {
    object = json.get<TextObject>();
  } else if (kind == "ink") {
    object = json.get<InkObject>();
  } else {
    object = json.get<ShapeObject>();  // rejects any kind that isn't a shape kind
  }
}

// Connections and the board

// A straight connection leaves out `route`, as connections did before they could bend.
void to_json(Json& json, const Connection& connection) {
  json = Json{{"id", connection.id}, {"kind", connection.kind}, {"from", nullable_json(connection.from)},
              {"to", nullable_json(connection.to)}, {"points", connection.points}};
  if (connection.route != ConnectionRoute::straight) {
    json["route"] = connection.route;
  }
}
void from_json(const Json& json, Connection& connection) {
  connection = read_object(json, "connection", [](ObjectReader& r) {
    return Connection{.id = r.get<ConnectionId>("id"), .kind = r.get<ConnectionKind>("kind"),
                      .from = r.nullable<ObjectId>("from"), .to = r.nullable<ObjectId>("to"),
                      .points = r.list<Point>("points", 2),
                      .route = r.optional<ConnectionRoute>("route").value_or(ConnectionRoute::straight)};
  });
}

void to_json(Json& json, const Board& board) {
  json = Json{{"revision", board.revision}, {"objects", board.objects}, {"connections", board.connections}};
}
void from_json(const Json& json, Board& board) {
  board = read_object(json, "board", [](ObjectReader& r) {
    return Board{.revision = r.integer("revision", 0), .objects = r.list<BoardObject>("objects", 0),
                 .connections = r.list<Connection>("connections", 0)};
  });
}

// Board operations

void to_json(Json& json, const CreateObjectOp& op) { json = Json{{"object", op.object}}; }
void from_json(const Json& json, CreateObjectOp& op) {
  op = read_object(json, "createObject", [](ObjectReader& r) { return CreateObjectOp{.object = r.get<BoardObject>("object")}; });
}

void to_json(Json& json, const BoardObjectChanges& changes) {
  json = Json::object();
  if (changes.box) {
    json["box"] = *changes.box;
  }
  if (changes.text) {
    json["text"] = *changes.text;
  }
  if (changes.region_ids) {
    json["regionIds"] = *changes.region_ids;
  }
}
void from_json(const Json& json, BoardObjectChanges& changes) {
  changes = read_object(json, "changes", [](ObjectReader& r) {
    return BoardObjectChanges{.box = r.optional<Box>("box"), .text = r.optional<std::string>("text"),
                              .region_ids = r.optional<std::vector<RegionId>>("regionIds")};
  });
  if (!changes.box && !changes.text && !changes.region_ids) {
    throw ProtocolError("changes: must name at least one field");
  }
}

void to_json(Json& json, const UpdateObjectOp& op) { json = Json{{"id", op.id}, {"changes", op.changes}}; }
void from_json(const Json& json, UpdateObjectOp& op) {
  op = read_object(json, "updateObject", [](ObjectReader& r) {
    return UpdateObjectOp{.id = r.get<ObjectId>("id"), .changes = r.get<BoardObjectChanges>("changes")};
  });
}

void to_json(Json& json, const CreateConnectionOp& op) { json = Json{{"connection", op.connection}}; }
void from_json(const Json& json, CreateConnectionOp& op) {
  op = read_object(json, "createConnection",
                   [](ObjectReader& r) { return CreateConnectionOp{.connection = r.get<Connection>("connection")}; });
}

}  // namespace inkcast::protocol
