#pragma once

#include <vector>

#include "protocol/board.hpp"
#include "protocol/board_op.hpp"
#include "protocol/browser_message.hpp"

namespace inkcast::board {

/** The session's board, kept in memory. Its revision only ever goes up, through patches and clears alike. */
class BoardStore {
 public:
  [[nodiscard]] const protocol::Board& current() const { return board_; }

  /** Applies at least one op and returns them as the patch to send, at the new revision. */
  protocol::PatchMessage apply(std::vector<protocol::BoardOp> ops);

  /** Empties the board for a new sheet, one revision up, so browsers take it over what they have. */
  const protocol::Board& reset();

 private:
  protocol::Board board_;
};

}  // namespace inkcast::board
