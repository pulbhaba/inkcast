#pragma once

#include <chrono>
#include <mutex>
#include <optional>
#include <utility>

#include "image/image.hpp"
#include "protocol/phone_message.hpp"

namespace inkcast::session {

/** One frame from the phone, as it arrived. */
struct Frame {
  protocol::FrameHeader header;
  image::Bytes jpeg;
  std::chrono::system_clock::time_point received_at;
};

/**
 * Holds the one frame waiting to be processed. A newer frame replaces a waiting one, so the server
 * never works through a backlog of pages the phone has already moved past. Safe to use from any thread.
 */
class LatestFrameSlot {
 public:
  void put(Frame frame) {
    const std::scoped_lock lock(mutex_);
    frame_ = std::move(frame);
  }

  /** The waiting frame, if any, leaving the slot empty. */
  [[nodiscard]] std::optional<Frame> take() {
    const std::scoped_lock lock(mutex_);
    return std::exchange(frame_, std::nullopt);
  }

 private:
  std::mutex mutex_;
  std::optional<Frame> frame_;
};

}  // namespace inkcast::session
