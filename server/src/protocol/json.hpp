#pragma once

#include <concepts>
#include <string>
#include <string_view>
#include <variant>

#include "protocol/ai_action.hpp"
#include "protocol/board_op.hpp"
#include "protocol/browser_message.hpp"
#include "protocol/phone_message.hpp"
#include "protocol/viewer_message.hpp"

namespace inkcast::protocol {

struct ParseError {
  std::string message;
};

template <class Message>
using ParseResult = std::variant<Message, ParseError>;

/** The messages that travel on their own, each with examples in protocol/examples/. */
template <class T>
concept TopLevelMessage = std::same_as<T, PhoneMessage> || std::same_as<T, BrowserMessage> ||
                          std::same_as<T, ViewerMessage> || std::same_as<T, BoardOp> ||
                          std::same_as<T, AiAction>;

/**
 * Parses one message from JSON text. Anything that breaks the protocol is a ParseError: invalid
 * JSON, an unknown `type` or `kind`, a missing or unknown field, a wrong type or an out-of-range value.
 */
template <TopLevelMessage Message>
ParseResult<Message> parse(std::string_view json);

template <TopLevelMessage Message>
std::string serialise(const Message& message);

}  // namespace inkcast::protocol
