#pragma once

#include <string_view>
#include <variant>

namespace inkcast::protocol {

/** Asks for the whole board again, after the browser saw a gap in revisions. */
struct RequestStateMessage {
  static constexpr std::string_view type_tag = "requestState";
};

/** A new sheet of paper: the board empties, and the next frame is the session's first again. */
struct ClearMessage {
  static constexpr std::string_view type_tag = "clear";
};

/** What the browser sends to the server. JSON `type` names the alternative. */
using ViewerMessage = std::variant<RequestStateMessage, ClearMessage>;

}  // namespace inkcast::protocol
