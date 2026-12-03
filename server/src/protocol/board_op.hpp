#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "protocol/board.hpp"

namespace inkcast::protocol {

struct CreateObjectOp {
  static constexpr std::string_view type_tag = "createObject";
  BoardObject object;
};

/** The fields an update replaces; at least one is set. Moving and resizing are box changes. */
struct BoardObjectChanges {
  std::optional<Box> box;
  std::optional<std::string> text;
  std::optional<std::vector<RegionId>> region_ids;
};

struct UpdateObjectOp {
  static constexpr std::string_view type_tag = "updateObject";
  ObjectId id;
  BoardObjectChanges changes;
};

struct CreateConnectionOp {
  static constexpr std::string_view type_tag = "createConnection";
  Connection connection;
};

/** One change to the board. JSON `type` names the alternative. */
using BoardOp = std::variant<CreateObjectOp, UpdateObjectOp, CreateConnectionOp>;

}  // namespace inkcast::protocol
