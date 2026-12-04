#include "collect/drawing_json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "protocol/json_codec.hpp"

namespace inkcast::collect {

namespace {

using protocol::Json;
using protocol::ObjectReader;
using protocol::ProtocolError;

constexpr std::string_view drawing_format = "inkcast-drawing";
constexpr std::string_view label_format = "inkcast-label";
constexpr int format_version = 1;

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool all_digits(std::string_view text) { return !text.empty() && std::ranges::all_of(text, is_digit); }

int read_int(ObjectReader& reader, std::string_view key, int minimum) {
  const auto value = reader.integer(key, minimum);
  if (value > std::numeric_limits<int>::max()) {
    throw ProtocolError("'" + std::string(key) + "' is too large");
  }
  return static_cast<int>(value);
}

image::PixelBox read_box(const Json& json, std::string_view what) {
  return protocol::read_object(json, what, [](ObjectReader& r) {
    return image::PixelBox{.x = read_int(r, "x", 0), .y = read_int(r, "y", 0), .width = read_int(r, "width", 1),
                           .height = read_int(r, "height", 1)};
  });
}

Json box_json(const image::PixelBox& box) {
  return Json{{"x", box.x}, {"y", box.y}, {"width", box.width}, {"height", box.height}};
}

sketch::Point read_point(const Json& json) {
  if (!json.is_array() || json.size() != 2 || !json[0].is_number() || !json[1].is_number()) {
    throw ProtocolError("a stroke point must be an [x, y] pair of numbers");
  }
  return {json[0].get<double>(), json[1].get<double>()};
}

sketch::Stroke read_stroke(const Json& json) {
  return protocol::read_object(json, "stroke", [](ObjectReader& r) {
    const auto closed = r.get<bool>("closed");
    const auto points = r.get<std::vector<Json>>("points");
    sketch::Stroke stroke{.points = {}, .closed = closed};
    for (const auto& point : points) {
      stroke.points.push_back(read_point(point));
    }
    return stroke;
  });
}

/** The name part of a drawing id, after checking the id is `<folder>/<name>`. */
std::string_view check_drawing_id(std::string_view id) {
  const auto slash = id.find('/');
  if (slash == std::string_view::npos || !is_folder_name(id.substr(0, slash)) || !is_drawing_name(id.substr(slash + 1))) {
    throw ProtocolError("a drawing id must look like 20261204-100432/0007-r12");
  }
  return id.substr(slash + 1);
}

void check_time(const std::string& text, std::string_view key) {
  if (!is_utc_time(text)) {
    throw ProtocolError("'" + std::string(key) + "' must be a UTC time such as 2026-12-04T00:20:13Z");
  }
}

Drawing read_drawing(ObjectReader& r) {
  r.expect("format", drawing_format);
  if (r.integer("version", 0) != format_version) {
    throw ProtocolError("'version' must be 1");
  }
  Drawing drawing;
  drawing.id = r.text("id");
  const std::string name(check_drawing_id(drawing.id));
  drawing.saved_at = r.text("savedAt");
  check_time(drawing.saved_at, "savedAt");
  protocol::read_object(r.get<Json>("page"), "page", [&drawing](ObjectReader& page) {
    drawing.page_width = read_int(page, "width", 1);
    drawing.page_height = read_int(page, "height", 1);
    return 0;
  });
  drawing.region = read_int(r, "region", 1);
  drawing.box = read_box(r.get<Json>("box"), "box");
  drawing.inside_of = r.nullable<int>("insideOf");
  drawing.photo = r.text("photo");
  drawing.photo_box = read_box(r.get<Json>("photoBox"), "photoBox");
  drawing.ink = r.text("ink");
  if (drawing.photo != name + ".jpg" || drawing.ink != name + ".png") {
    throw ProtocolError("'photo' and 'ink' must be the drawing's own .jpg and .png");
  }
  drawing.stroke_width = r.number("strokeWidth");
  for (const auto& stroke : r.get<std::vector<Json>>("strokes")) {
    drawing.strokes.push_back(read_stroke(stroke));
  }
  return drawing;
}

Label read_label(ObjectReader& r) {
  r.expect("format", label_format);
  if (r.integer("version", 0) != format_version) {
    throw ProtocolError("'version' must be 1");
  }
  Label label;
  label.drawing = r.text("drawing");
  check_drawing_id(label.drawing);
  label.label = r.text("label");
  if (std::ranges::find(label_names, label.label) == label_names.end()) {
    throw ProtocolError("unknown label '" + label.label + "'");
  }
  label.labelled_at = r.text("labelledAt");
  check_time(label.labelled_at, "labelledAt");
  label.note = r.optional<std::string>("note");
  return label;
}

template <class T, class Read>
std::variant<T, protocol::ParseError> parse_with(std::string_view json, std::string_view what, Read read) {
  try {
    return protocol::read_object(Json::parse(json), what, read);
  } catch (const Json::exception& error) {
    return protocol::ParseError{error.what()};
  } catch (const ProtocolError& error) {
    return protocol::ParseError{error.what()};
  }
}

double tenth(double value) { return std::round(value * 10) / 10; }

}  // namespace

bool is_utc_time(std::string_view text) {
  // 2026-12-04T00:20:13Z
  constexpr std::string_view shape = "dddd-dd-ddTdd:dd:ddZ";
  if (text.size() != shape.size()) {
    return false;
  }
  for (std::size_t i = 0; i < shape.size(); ++i) {
    if (shape[i] == 'd' ? !is_digit(text[i]) : text[i] != shape[i]) {
      return false;
    }
  }
  return true;
}

bool is_folder_name(std::string_view text) {
  return text.size() == 15 && all_digits(text.substr(0, 8)) && text[8] == '-' && all_digits(text.substr(9));
}

bool is_drawing_name(std::string_view text) {
  const auto dash = text.find("-r");
  return dash != std::string_view::npos && dash >= 4 && all_digits(text.substr(0, dash)) &&
         all_digits(text.substr(dash + 2));
}

std::variant<Drawing, protocol::ParseError> parse_drawing(std::string_view json) {
  return parse_with<Drawing>(json, "drawing", read_drawing);
}

std::variant<Label, protocol::ParseError> parse_label(std::string_view json) {
  return parse_with<Label>(json, "label", read_label);
}

std::string serialise(const Drawing& drawing) {
  Json strokes = Json::array();
  for (const auto& stroke : drawing.strokes) {
    Json points = Json::array();
    for (const auto& point : stroke.points) {
      points.push_back(Json::array({tenth(point.x), tenth(point.y)}));
    }
    strokes.push_back(Json{{"closed", stroke.closed}, {"points", std::move(points)}});
  }
  const Json json{
      {"format", drawing_format},
      {"version", format_version},
      {"id", drawing.id},
      {"savedAt", drawing.saved_at},
      {"page", Json{{"width", drawing.page_width}, {"height", drawing.page_height}}},
      {"region", drawing.region},
      {"box", box_json(drawing.box)},
      {"insideOf", protocol::nullable_json(drawing.inside_of)},
      {"photo", drawing.photo},
      {"photoBox", box_json(drawing.photo_box)},
      {"ink", drawing.ink},
      {"strokeWidth", tenth(drawing.stroke_width)},
      {"strokes", std::move(strokes)},
  };
  return json.dump(2) + "\n";
}

std::string serialise(const Label& label) {
  Json json{
      {"format", label_format},
      {"version", format_version},
      {"drawing", label.drawing},
      {"label", label.label},
      {"labelledAt", label.labelled_at},
  };
  if (label.note) {
    json["note"] = *label.note;
  }
  return json.dump(2) + "\n";
}

}  // namespace inkcast::collect
