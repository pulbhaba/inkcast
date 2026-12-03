#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "protocol/board.hpp"
#include "protocol/board_op.hpp"

namespace inkcast::protocol {

struct InitialStateMessage {
  static constexpr std::string_view type_tag = "initialState";
  Board board;
};

/** `revision` is the board's revision after the ops, so it is at least 1; there is at least one op. */
struct PatchMessage {
  static constexpr std::string_view type_tag = "patch";
  std::int64_t revision = 1;
  std::vector<BoardOp> ops;
};

enum class PhoneState { waiting_for_phone, connected, disconnected };
enum class Stage { idle, processing_image, interpreting };

/** Timings of the last processed frame, in milliseconds; empty until a frame has reached that step. */
struct Timings {
  std::optional<double> capture_to_server_ms;
  std::optional<double> image_processing_ms;
  std::optional<double> interpreting_ms;
};

struct StatusMessage {
  static constexpr std::string_view type_tag = "status";
  PhoneState phone = PhoneState::waiting_for_phone;
  Stage stage = Stage::idle;
  Timings timings;
};

struct WarningMessage {
  static constexpr std::string_view type_tag = "warning";
  std::string message;
};

/** What the server sends to the browser. JSON `type` names the alternative. */
using BrowserMessage = std::variant<InitialStateMessage, PatchMessage, StatusMessage, WarningMessage>;

}  // namespace inkcast::protocol
