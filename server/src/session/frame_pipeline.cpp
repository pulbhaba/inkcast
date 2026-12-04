#include "session/frame_pipeline.hpp"

#include <chrono>
#include <exception>
#include <utility>

#include "image/codec.hpp"

namespace inkcast::session {

namespace {

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

}  // namespace

FrameResult FramePipeline::run(std::span<const std::uint8_t> jpeg, const PageMemory& memory, const protocol::Board& board,
                               interpret::VisionInterpreter& interpreter,
                               const std::function<void(double image_processing_ms)>& on_interpreting) const {
  const auto started = Clock::now();
  auto decoded = image::decode_jpeg(jpeg);
  if (const auto* error = std::get_if<image::DecodeError>(&decoded)) {
    return {.outcome = Unreadable{error->message}, .memory = std::nullopt, .image_processing_ms = ms_since(started),
            .interpreting_ms = std::nullopt};
  }
  auto& page = std::get<image::RgbImage>(decoded);
  auto mask = extractor.extract(page);
  const ink::InkMask blank = memory.accepted ? ink::InkMask{} : ink::without_ink(mask);
  const ink::InkMask& previous = memory.accepted ? *memory.accepted : blank;
  auto change = diff.new_regions(previous, mask, memory.known);
  auto* found = std::get_if<ink::NewRegions>(&change);
  if (found == nullptr) {
    // With no new ink only the paper is taken on, so slow lighting drift doesn't build up into a
    // "lighting changed" skip; a disturbed page changes nothing.
    std::optional<PageMemory> next;
    if (std::holds_alternative<ink::NoChange>(change)) {
      next = PageMemory{.accepted = ink::InkMask{previous.ink, std::move(mask.paper)}, .known = memory.known};
    }
    return {.outcome = Skipped{std::move(change)}, .memory = std::move(next), .image_processing_ms = ms_since(started),
            .interpreting_ms = std::nullopt};
  }
  auto marked = marker.render(page, found->regions);
  const double image_processing_ms = ms_since(started);
  if (on_interpreting) {
    on_interpreting(image_processing_ms);
  }
  const auto asked = Clock::now();
  std::vector<protocol::AiAction> actions;
  try {
    actions = interpreter.interpret(
        {.marked_jpeg = marked, .regions = found->regions, .new_ink = std::move(found->new_ink), .board = board});
  } catch (const std::exception& error) {
    // InterpretError by contract; anything else from an interpreter is treated the same, as no answer.
    return {.outcome = InterpretFailed{error.what()}, .memory = std::nullopt, .image_processing_ms = image_processing_ms,
            .interpreting_ms = ms_since(asked)};
  }
  const double interpreting_ms = ms_since(asked);
  auto plan = planner.plan(actions, found->regions, board);
  PageMemory next{.accepted = std::move(mask), .known = memory.known};
  // Memory keeps regions for numbering and for what they're inside, not their ink, so it doesn't grow.
  for (const auto& region : found->regions) {
    next.known.push_back({region.number, region.box, region.pixel_count, {}, region.inside_of});
  }
  return {.outcome = Planned{.regions = found->regions, .marked_jpeg = std::move(marked), .plan = std::move(plan),
                             .page = std::move(page)},
          .memory = std::move(next), .image_processing_ms = image_processing_ms, .interpreting_ms = interpreting_ms};
}

}  // namespace inkcast::session
