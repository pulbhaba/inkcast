#include "interpret/answer.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <utility>
#include <variant>

#include "protocol/json.hpp"

namespace inkcast::interpret {
namespace {

using Json = nlohmann::ordered_json;

Json string_array() { return Json{{"type", "array"}, {"items", {{"type", "string"}}}}; }

Json string_enum(Json values) { return Json{{"type", "string"}, {"enum", std::move(values)}}; }

/** An object tagged with `type`, first, then exactly these properties in order, all required. */
Json strict_object(const std::string& type_tag, const Json& fields) {
  Json properties = {{"type", string_enum(Json::array({type_tag}))}};
  for (const auto& [name, schema] : fields.items()) {
    properties[name] = schema;
  }
  Json required = Json::array();
  for (const auto& [name, schema] : properties.items()) {
    required.push_back(name);
  }
  return Json{{"type", "object"}, {"properties", std::move(properties)}, {"required", std::move(required)},
              {"additionalProperties", false}};
}

/** The shapes already on the board that wholly contain `box`, innermost first. */
std::vector<const protocol::ShapeObject*> shapes_around(const image::PixelBox& box, const protocol::Board& board) {
  std::vector<const protocol::ShapeObject*> around;
  for (const auto& object : board.objects) {
    const auto* shape = std::get_if<protocol::ShapeObject>(&object);
    if (shape != nullptr && shape->box.x <= box.x && shape->box.y <= box.y &&
        shape->box.x + shape->box.width >= box.x + box.width && shape->box.y + shape->box.height >= box.y + box.height) {
      around.push_back(shape);
    }
  }
  std::sort(around.begin(), around.end(), [](const auto* a, const auto* b) {
    return a->box.width * a->box.height < b->box.width * b->box.height;
  });
  return around;
}

const char* kind_name(protocol::ShapeKind kind) {
  switch (kind) {
    case protocol::ShapeKind::rectangle:
      return "rectangle";
    case protocol::ShapeKind::ellipse:
      return "ellipse";
    case protocol::ShapeKind::diamond:
      return "diamond";
    case protocol::ShapeKind::triangle:
      return "triangle";
    case protocol::ShapeKind::pentagon:
      return "pentagon";
    case protocol::ShapeKind::hexagon:
      return "hexagon";
    case protocol::ShapeKind::star:
      return "star";
  }
  return "shape";
}

/** Drops a Markdown code fence around `text`, if there is one. */
std::string_view without_fence(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos || text.substr(first, 3) != "```") {
    return text;
  }
  const auto body = text.find('\n', first);
  const auto close = text.rfind("```");
  if (body == std::string_view::npos || close <= body) {
    return text;
  }
  return text.substr(body + 1, close - body - 1);
}

}  // namespace

const std::string_view system_prompt =
    R"(You read a photo of a hand-drawn diagram on paper. Each piece of new ink has a numbered box drawn around it. Say what the new ink is, as a list of actions.

The numbered boxes are thin red outlines that Inkcast drew on the photo to point at the new ink; they are not part of the drawing. Judge only the dark pen ink inside each box: a word with a red box around it is text, not a rectangle.

Rules:
- Name new ink only by its region number, as a string such as "4", and things already on the board only by their object id. Never give coordinates, sizes or positions: code places everything.
- Put every region number in exactly one action.
- shape: regions that draw a rectangle, ellipse, diamond, triangle, pentagon, hexagon or star (five-pointed, drawn as an outline or as crossing lines). Name the kind even when the shape is turned: code works out how it is turned. "text" is the words written inside it, or null.
- text: handwriting that is not part of a new shape, exactly as written. Use it for words written inside an existing shape too.
- connection: a line, or an arrow when it has an arrowhead. "from" is the tail end and "to" the head end; each names the new region or existing object it touches, or is null when it touches nothing. "route" is "straight" for a straight stroke, "curved" for one that bends smoothly like an arc, or "elbow" for one made of straight legs across and down the page with right-angled corners; code traces its path.
- uncertainInk: a region you cannot read or identify with confidence. Use it rather than guess, but decide region by region: one unclear region is no reason to give up on the others.
- A region may hold a shape with a line or arrow touching it, since touching strokes are one piece of ink. Describe it by its main shape, and give the line's other regions their own action.
- A shape drawn with a gap may be split over several regions: put them all in one shape action.
- Ink without a numbered box is already on the board: don't describe it again.
- Answer with a JSON object of the form {"actions": [...]} and nothing else.)";

Json answer_schema() {
  const Json end = {{"anyOf", Json::array({strict_object("region", {{"regionId", {{"type", "string"}}}}),
                                           strict_object("object", {{"objectId", {{"type", "string"}}}}),
                                           {{"type", "null"}}})}};
  const Json actions = Json::array({
      strict_object("shape", {{"kind", string_enum({"rectangle", "ellipse", "diamond", "triangle", "pentagon", "hexagon", "star"})},
                              {"regionIds", string_array()},
                              {"text", {{"anyOf", Json::array({{{"type", "string"}}, {{"type", "null"}}})}}}}),
      strict_object("text", {{"regionIds", string_array()}, {"text", {{"type", "string"}}}}),
      strict_object("connection", {{"kind", string_enum({"arrow", "line"})},
                                   {"regionIds", string_array()},
                                   {"from", end},
                                   {"to", end},
                                   {"route", string_enum({"straight", "curved", "elbow"})}}),
      strict_object("uncertainInk", {{"regionIds", string_array()}}),
  });
  return Json{{"type", "object"},
              {"properties", {{"actions", {{"type", "array"}, {"items", {{"anyOf", actions}}}}}}},
              {"required", Json::array({"actions"})},
              {"additionalProperties", false}};
}

std::string describe_frame(const InterpretInput& input) {
  std::string text =
      "New regions, numbered as in the image. Each box is x, y, width, height in the original page's pixels, "
      "to show where it is; answer with the numbers only.\n";
  for (const auto& region : input.regions) {
    text += "- region " + std::to_string(region.number) + ": " + std::to_string(region.box.x) + ", " +
            std::to_string(region.box.y) + ", " + std::to_string(region.box.width) + ", " +
            std::to_string(region.box.height);
    // Where things are is code's job: saying so helps a model tell a label from a new shape.
    if (region.inside_of) {
      // A region of an earlier frame is named in the regionIds of the board object drawn from it.
      const bool this_frame =
          std::ranges::any_of(input.regions, [&](const ink::Region& r) { return r.number == *region.inside_of; });
      text += ", inside region " + std::to_string(*region.inside_of) + (this_frame ? "" : " from an earlier frame");
    }
    if (const auto around = shapes_around(region.box, input.board); !around.empty()) {
      text += ", inside existing " + std::string(kind_name(around.front()->kind)) + " " + around.front()->id.value;
      if (!around.front()->text) {
        text += " (which has no text yet)";
      }
    }
    text += "\n";
  }
  // The board's JSON is the browser's initialState message without its envelope.
  const auto message = protocol::serialise(protocol::BrowserMessage{protocol::InitialStateMessage{.board = input.board}});
  text += "\nThe board before this frame:\n" + nlohmann::json::parse(message).at("board").dump();
  return text;
}

std::string base64(const image::Bytes& bytes) {
  constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((bytes.size() + 2) / 3 * 4);
  for (std::size_t i = 0; i < bytes.size(); i += 3) {
    const std::size_t left = bytes.size() - i;
    const std::uint32_t chunk = (std::uint32_t{bytes[i]} << 16) | (left > 1 ? std::uint32_t{bytes[i + 1]} << 8 : 0U) |
                                (left > 2 ? std::uint32_t{bytes[i + 2]} : 0U);
    out += alphabet[(chunk >> 18) & 0x3FU];
    out += alphabet[(chunk >> 12) & 0x3FU];
    out += left > 1 ? alphabet[(chunk >> 6) & 0x3FU] : '=';
    out += left > 2 ? alphabet[chunk & 0x3FU] : '=';
  }
  return out;
}

std::vector<protocol::AiAction> parse_answer(std::string_view text, std::string_view model_name) {
  const auto answer = nlohmann::json::parse(without_fence(text), nullptr, false);
  if (answer.is_discarded()) {
    throw InterpretError(std::string(model_name) + "'s answer is not JSON: " + std::string(text.substr(0, 200)));
  }
  if (!answer.is_object() || answer.size() != 1 || !answer.contains("actions") || !answer["actions"].is_array()) {
    throw InterpretError(std::string(model_name) + "'s answer is not an object with just an 'actions' list: " +
                         answer.dump());
  }
  std::vector<protocol::AiAction> actions;
  for (const auto& item : answer["actions"]) {
    auto parsed = protocol::parse<protocol::AiAction>(item.dump());
    if (const auto* error = std::get_if<protocol::ParseError>(&parsed)) {
      // One bad action costs only its own regions: they are shown as drawn, and the rest of the answer stands.
      std::clog << "inkcast: " << model_name << "'s action " << item.dump() << " breaks the protocol (" << error->message
                << "); its ink is shown as drawn\n";
      protocol::UncertainInkAction uncertain;
      if (item.is_object() && item.contains("regionIds") && item["regionIds"].is_array()) {
        for (const auto& id : item["regionIds"]) {
          if (id.is_string()) {
            uncertain.region_ids.push_back({id.get<std::string>()});
          }
        }
      }
      if (!uncertain.region_ids.empty()) {
        actions.emplace_back(std::move(uncertain));
      }
      continue;
    }
    actions.push_back(std::get<protocol::AiAction>(std::move(parsed)));
  }
  return actions;
}

}  // namespace inkcast::interpret
