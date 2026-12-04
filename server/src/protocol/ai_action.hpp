#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "protocol/board.hpp"

namespace inkcast::protocol {

/*
 * What the model may say about the numbered regions of new ink. It names regions and existing
 * objects only and never gives coordinates: code works out where everything goes.
 */

struct RegionEnd {
  static constexpr std::string_view type_tag = "region";
  RegionId region_id;
};

struct ObjectEnd {
  static constexpr std::string_view type_tag = "object";
  ObjectId object_id;
};

/** What a connection's end touches: a region of new ink or an object already on the board. */
using ConnectionEnd = std::variant<RegionEnd, ObjectEnd>;

/**
 * The regions form a shape, with the text written inside it if any. A turned shape's box and turn
 * come from its ink, never from the model.
 */
struct ShapeAction {
  static constexpr std::string_view type_tag = "shape";
  std::vector<RegionId> region_ids;
  ShapeKind kind = ShapeKind::rectangle;
  std::optional<std::string> text;
};

/** The regions are handwriting; inside an existing shape, the planner adds it to that shape. */
struct TextAction {
  static constexpr std::string_view type_tag = "text";
  std::vector<RegionId> region_ids;
  std::string text;
};

/**
 * The regions are a line or arrow; an end is empty when it touches nothing. The route says only how
 * it runs (JSON `route`, straight when left out); the planner lays out its points from the ink.
 */
struct ConnectionAction {
  static constexpr std::string_view type_tag = "connection";
  std::vector<RegionId> region_ids;
  ConnectionKind kind = ConnectionKind::arrow;
  std::optional<ConnectionEnd> from;
  std::optional<ConnectionEnd> to;
  ConnectionRoute route = ConnectionRoute::straight;
};

/** The model isn't sure what the regions are; they become an ink object, never a guess. */
struct UncertainInkAction {
  static constexpr std::string_view type_tag = "uncertainInk";
  std::vector<RegionId> region_ids;
};

/** One thing the model says about the new ink. JSON `type` names the alternative. */
using AiAction = std::variant<ShapeAction, TextAction, ConnectionAction, UncertainInkAction>;

}  // namespace inkcast::protocol
