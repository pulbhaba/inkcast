#include "protocol/frame_message.hpp"

#include <string>
#include <string_view>
#include <variant>

namespace inkcast::protocol {

namespace {

constexpr std::size_t length_bytes = 4;

}  // namespace

std::vector<std::uint8_t> encode_frame(const FrameHeader& header, std::span<const std::uint8_t> jpeg) {
  const std::string json = serialise(PhoneMessage{header});
  const auto length = static_cast<std::uint32_t>(json.size());
  std::vector<std::uint8_t> message;
  message.reserve(length_bytes + json.size() + jpeg.size());
  for (int shift = 24; shift >= 0; shift -= 8) {
    message.push_back(static_cast<std::uint8_t>((length >> shift) & 0xFFU));
  }
  for (const char c : json) {
    message.push_back(static_cast<std::uint8_t>(c));
  }
  message.insert(message.end(), jpeg.begin(), jpeg.end());
  return message;
}

ParseResult<FrameMessage> decode_frame(std::span<const std::uint8_t> message) {
  if (message.size() < length_bytes) {
    return ParseError{"a frame message starts with a 4-byte header length"};
  }
  std::uint32_t length = 0;
  for (std::size_t i = 0; i < length_bytes; ++i) {
    length = (length << 8) | message[i];
  }
  if (length > message.size() - length_bytes) {
    return ParseError{"the frame header is longer than the message"};
  }
  const auto header_bytes = message.subspan(length_bytes, length);
  const std::string_view text(reinterpret_cast<const char*>(header_bytes.data()), header_bytes.size());
  const auto parsed = parse<PhoneMessage>(text);
  if (const auto* error = std::get_if<ParseError>(&parsed)) {
    return *error;
  }
  const auto* header = std::get_if<FrameHeader>(&std::get<PhoneMessage>(parsed));
  if (header == nullptr) {
    return ParseError{"a binary message must carry a 'frame' header"};
  }
  const auto jpeg = message.subspan(length_bytes + length);
  return FrameMessage{.header = *header, .jpeg = {jpeg.begin(), jpeg.end()}};
}

}  // namespace inkcast::protocol
