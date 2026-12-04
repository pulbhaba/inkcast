#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "image/image.hpp"
#include "protocol/json.hpp"
#include "sketch/sketch.hpp"

namespace inkcast::collect {

/** One collected drawing, as `protocol/drawings.md` describes it: only the drawing, never a reading of it. */
struct Drawing {
  /** `<folder>/<name>`, such as `20261204-100432/0007-r12`. */
  std::string id;
  /** UTC, ISO 8601, whole seconds. */
  std::string saved_at;
  int page_width = 0;
  int page_height = 0;
  int region = 0;
  image::PixelBox box;
  std::optional<int> inside_of;
  std::string photo;
  image::PixelBox photo_box;
  std::string ink;
  double stroke_width = 0;
  /** Points relative to `box`. */
  std::vector<sketch::Stroke> strokes;
};

/** A person's label for one drawing. */
struct Label {
  std::string drawing;
  std::string label;
  /** UTC, ISO 8601, whole seconds. */
  std::string labelled_at;
  std::optional<std::string> note;
};

/** Every label a drawing may have, in the order the labelling page shows them. */
inline constexpr std::array<std::string_view, 14> label_names{
    "rectangle", "ellipse", "diamond",          "triangle",        "pentagon", "hexagon", "star",
    "line",      "arrow",   "curved-connector", "elbow-connector", "writing",  "other",   "not-one-drawing"};

/** Whether `text` is a UTC time such as `2026-12-04T00:20:13Z`. */
[[nodiscard]] bool is_utc_time(std::string_view text);

/** A folder name such as `20261204-100432`. */
[[nodiscard]] bool is_folder_name(std::string_view text);

/** A drawing name such as `0007-r12`: four or more digits, `-r`, then digits. */
[[nodiscard]] bool is_drawing_name(std::string_view text);

/** Reads a drawing; any other field, a missing one or a wrong value is a ParseError. */
[[nodiscard]] std::variant<Drawing, protocol::ParseError> parse_drawing(std::string_view json);

/** Reads a label; the label must be one of `label_names`, and no other field is allowed. */
[[nodiscard]] std::variant<Label, protocol::ParseError> parse_label(std::string_view json);

[[nodiscard]] std::string serialise(const Drawing& drawing);
[[nodiscard]] std::string serialise(const Label& label);

}  // namespace inkcast::collect
