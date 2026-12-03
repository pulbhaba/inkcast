#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace inkcast::protocol {

struct HelloMessage {
  static constexpr std::string_view type_tag = "hello";
  std::string pairing_token;
};

/** The JSON header of a binary frame message; the JPEG that follows it arrives in a later milestone. */
struct FrameHeader {
  static constexpr std::string_view type_tag = "frame";
  std::int64_t seq = 0;
  /** Milliseconds since the Unix epoch, on the phone's clock. */
  std::int64_t captured_at = 0;
};

struct HeartbeatMessage {
  static constexpr std::string_view type_tag = "heartbeat";
  /** Milliseconds since the Unix epoch, on the phone's clock. */
  std::int64_t sent_at = 0;
};

/** What the phone sends to the server. JSON `type` names the alternative. */
using PhoneMessage = std::variant<HelloMessage, FrameHeader, HeartbeatMessage>;

}  // namespace inkcast::protocol
