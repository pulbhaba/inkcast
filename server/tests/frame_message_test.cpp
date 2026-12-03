#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include <doctest/doctest.h>

#include "protocol/frame_message.hpp"

namespace {

namespace protocol = inkcast::protocol;

}  // namespace

TEST_CASE("a frame message is a big-endian header length, the JSON header and the JPEG") {
  const std::vector<std::uint8_t> jpeg{0xFF, 0xD8, 0xFF, 0xD9};
  const auto message = protocol::encode_frame({.seq = 12, .captured_at = 1796263200000}, jpeg);
  const std::string header = R"({"capturedAt":1796263200000,"seq":12,"type":"frame"})";
  REQUIRE(message.size() == 4 + header.size() + jpeg.size());
  CHECK(message[0] == 0);
  CHECK(message[3] == header.size());
  CHECK(std::string(reinterpret_cast<const char*>(message.data() + 4), header.size()) == header);

  const auto decoded = protocol::decode_frame(message);
  REQUIRE(std::holds_alternative<protocol::FrameMessage>(decoded));
  const auto& frame = std::get<protocol::FrameMessage>(decoded);
  CHECK(frame.header.seq == 12);
  CHECK(frame.header.captured_at == 1796263200000);
  CHECK(frame.jpeg == jpeg);
}

TEST_CASE("a frame message with a short or wrong header is rejected") {
  const std::vector<std::uint8_t> too_long{0, 0, 1, 0, '{', '}'};
  CHECK(std::holds_alternative<protocol::ParseError>(protocol::decode_frame(too_long)));

  const std::string hello = R"({"type":"hello","pairingToken":"lan"})";
  std::vector<std::uint8_t> not_a_frame{0, 0, 0, static_cast<std::uint8_t>(hello.size())};
  for (const char c : hello) {
    not_a_frame.push_back(static_cast<std::uint8_t>(c));
  }
  CHECK(std::holds_alternative<protocol::ParseError>(protocol::decode_frame(not_a_frame)));
}
