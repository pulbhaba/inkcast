#pragma once

#include <span>
#include <string>
#include <vector>

#include "ink/region_diff.hpp"
#include "protocol/ai_action.hpp"
#include "protocol/board.hpp"
#include "protocol/board_op.hpp"

namespace inkcast::board {

/** The board changes for one answer, and why any action in it was left out. */
struct Plan {
  std::vector<protocol::BoardOp> ops;
  std::vector<std::string> skipped;
};

/**
 * Turns the model's answer into board changes. The model only says what the regions are; every
 * coordinate comes from the regions' boxes, so shapes are clean and can't drift or be invented.
 * Actions naming a region not in this frame, a region another action already used, or an object
 * not on the board are skipped. Ids are `o<n>` and `c<n>`, numbered after the board's own.
 */
struct ActionPlanner {
  [[nodiscard]] Plan plan(std::span<const protocol::AiAction> actions, std::span<const ink::Region> regions,
                          const protocol::Board& board) const;
};

}  // namespace inkcast::board
