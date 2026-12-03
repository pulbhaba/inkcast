#include <doctest/doctest.h>

#include "session/latest_frame_slot.hpp"

TEST_CASE("a newer frame replaces the one waiting in the slot") {
  using inkcast::session::Frame;
  inkcast::session::LatestFrameSlot slot;
  CHECK_FALSE(slot.take().has_value());

  slot.put(Frame{.header = {.seq = 1, .captured_at = 100}, .jpeg = {1}, .received_at = {}});
  slot.put(Frame{.header = {.seq = 2, .captured_at = 200}, .jpeg = {2}, .received_at = {}});
  const auto taken = slot.take();
  REQUIRE(taken.has_value());
  CHECK(taken->header.seq == 2);
  CHECK_FALSE(slot.take().has_value());
}
