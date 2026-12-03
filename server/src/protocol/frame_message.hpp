#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "protocol/json.hpp"
#include "protocol/phone_message.hpp"

namespace inkcast::protocol {

/** The largest binary message the server takes from the phone: a 1600 px JPEG is well under it. */
inline constexpr std::size_t max_frame_message_bytes = 1024 * 1024;

/** A frame as the phone sends it in one binary WebSocket message. */
struct FrameMessage {
  FrameHeader header;
  std::vector<std::uint8_t> jpeg;
};

/** A 4-byte big-endian length `N`, then `N` bytes of the `frame` JSON header, then the JPEG. */
std::vector<std::uint8_t> encode_frame(const FrameHeader& header, std::span<const std::uint8_t> jpeg);

/** Splits a binary message into its header and JPEG; the JPEG itself isn't checked here. */
ParseResult<FrameMessage> decode_frame(std::span<const std::uint8_t> message);

}  // namespace inkcast::protocol
