#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

#include "collect/drawing_json.hpp"
#include "image/image.hpp"
#include "ink/region_diff.hpp"

namespace inkcast::collect {

/** `20261204-100432`: the time in local time, for a run's folder. */
[[nodiscard]] std::string folder_name(std::chrono::system_clock::time_point time);

/** `2026-12-04T00:04:40Z`: the time in UTC, to whole seconds. */
[[nodiscard]] std::string utc_time(std::chrono::system_clock::time_point time);

/** `0007-r12`: a frame's sequence number, four digits or more, and a region's number. */
[[nodiscard]] std::string drawing_name(std::int64_t seq, int region);

/** `box` grown by `margin` pixels each way and clipped to a `width` by `height` page. */
[[nodiscard]] image::PixelBox grown_box(const image::PixelBox& box, int margin, int width, int height);

/** The drawing file for one region, with its strokes traced from the region's own ink. */
[[nodiscard]] Drawing make_drawing(const std::string& folder, std::int64_t seq, const ink::Region& region, int page_width,
                                   int page_height, std::chrono::system_clock::time_point saved_at);

/**
 * Saves each region of new ink for labelling, as `protocol/drawings.md` describes: under `root`, in
 * one folder named for when the collector was made, `<name>.json`, `<name>.jpg` (the page cut to the
 * drawing's photoBox) and `<name>.png` (the region's ink). Only the drawing is saved, never a reading
 * of it. Folders are made as needed; a file that can't be written is logged and skipped, never thrown.
 */
class Collector {
 public:
  explicit Collector(std::filesystem::path root,
                     std::chrono::system_clock::time_point started = std::chrono::system_clock::now());

  /** Writes every region that has its own ink; returns how many were saved. */
  int save(std::int64_t seq, const image::RgbImage& page, std::span<const ink::Region> regions) const;

  [[nodiscard]] const std::filesystem::path& folder() const { return folder_; }

 private:
  std::filesystem::path folder_;
  std::string folder_name_;
};

}  // namespace inkcast::collect
