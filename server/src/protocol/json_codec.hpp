#pragma once

// nlohmann/json hooks for the protocol types, shared by the protocol's .cpp files only.

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "protocol/ai_action.hpp"
#include "protocol/board_op.hpp"
#include "protocol/browser_message.hpp"
#include "protocol/phone_message.hpp"
#include "protocol/viewer_message.hpp"

namespace inkcast::protocol {

using Json = nlohmann::json;

/** Valid JSON that breaks the protocol; parse() turns it into a ParseError. */
class ProtocolError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/** Reads one JSON object field by field; `finish` rejects any field that wasn't read. */
class ObjectReader {
 public:
  ObjectReader(const Json& json, std::string_view what);

  template <class T>
  T get(std::string_view key) {
    return field(key).get<T>();
  }
  /** The field must be present; JSON null gives an empty optional. */
  template <class T>
  std::optional<T> nullable(std::string_view key) {
    const Json& value = field(key);
    return value.is_null() ? std::nullopt : std::optional<T>(value.get<T>());
  }
  /** The field may be left out. */
  template <class T>
  std::optional<T> optional(std::string_view key) {
    return json_.contains(key) ? std::optional<T>(get<T>(key)) : std::nullopt;
  }
  template <class T>
  std::vector<T> list(std::string_view key, std::size_t min_items) {
    auto items = get<std::vector<T>>(key);
    if (items.size() < min_items) {
      fail("'" + std::string(key) + "' needs at least " + std::to_string(min_items) + " item(s)");
    }
    return items;
  }
  std::int64_t integer(std::string_view key, std::int64_t minimum);
  double number(std::string_view key);
  /** A number that may be left out. */
  std::optional<double> optional_number(std::string_view key);
  /** A non-empty string. */
  std::string text(std::string_view key);
  /** The field must hold exactly this string, e.g. `"kind": "text"`. */
  void expect(std::string_view key, std::string_view literal);
  void finish() const;

 private:
  const Json& field(std::string_view key);
  [[noreturn]] void fail(const std::string& problem) const;

  const Json& json_;
  std::string what_;
  std::set<std::string, std::less<>> read_;
};

/** Reads an object with `build`, then rejects the fields it didn't read. */
template <class Build>
auto read_object(const Json& json, std::string_view what, Build build) {
  ObjectReader reader(json, what);
  auto value = build(reader);
  reader.finish();
  return value;
}

template <class T>
Json nullable_json(const std::optional<T>& value) {
  return value ? Json(*value) : Json(nullptr);
}

template <class Tag>
void to_json(Json& json, const Id<Tag>& id) {
  json = id.value;
}
void check_id(const std::string& value);
template <class Tag>
void from_json(const Json& json, Id<Tag>& id) {
  id.value = json.get<std::string>();
  check_id(id.value);
}

/**
 * Enums travel as their names. Each enum has an `enum_name` overload (a switch, so a missing case
 * is a compile error) and a list of its values for reading.
 */
template <class Enum, std::size_t Count>
Enum enum_from_json(const Json& json, const std::array<Enum, Count>& values, std::string_view what) {
  const auto name = json.get<std::string>();
  for (const Enum value : values) {
    if (enum_name(value) == name) {
      return value;
    }
  }
  throw ProtocolError("unknown " + std::string(what) + " '" + name + "'");
}

/** Variants whose JSON `type` field names the alternative. */
template <class T>
concept TypeTagged = requires {
  { T::type_tag } -> std::convertible_to<std::string_view>;
};

#define INKCAST_JSON_CODEC(Type)                     \
  void to_json(Json& json, const Type& value);       \
  void from_json(const Json& json, Type& value)

INKCAST_JSON_CODEC(Point);
INKCAST_JSON_CODEC(Box);
INKCAST_JSON_CODEC(ShapeKind);
INKCAST_JSON_CODEC(ConnectionKind);
INKCAST_JSON_CODEC(ConnectionRoute);
INKCAST_JSON_CODEC(ShapeObject);
INKCAST_JSON_CODEC(TextObject);
INKCAST_JSON_CODEC(InkObject);
INKCAST_JSON_CODEC(BoardObject);
INKCAST_JSON_CODEC(Connection);
INKCAST_JSON_CODEC(Board);
INKCAST_JSON_CODEC(CreateObjectOp);
INKCAST_JSON_CODEC(BoardObjectChanges);
INKCAST_JSON_CODEC(UpdateObjectOp);
INKCAST_JSON_CODEC(CreateConnectionOp);
INKCAST_JSON_CODEC(HelloMessage);
INKCAST_JSON_CODEC(FrameHeader);
INKCAST_JSON_CODEC(HeartbeatMessage);
INKCAST_JSON_CODEC(InitialStateMessage);
INKCAST_JSON_CODEC(PatchMessage);
INKCAST_JSON_CODEC(PhoneState);
INKCAST_JSON_CODEC(Stage);
INKCAST_JSON_CODEC(Timings);
INKCAST_JSON_CODEC(StatusMessage);
INKCAST_JSON_CODEC(WarningMessage);
INKCAST_JSON_CODEC(RequestStateMessage);
INKCAST_JSON_CODEC(ClearMessage);
INKCAST_JSON_CODEC(RegionEnd);
INKCAST_JSON_CODEC(ObjectEnd);
INKCAST_JSON_CODEC(ShapeAction);
INKCAST_JSON_CODEC(TextAction);
INKCAST_JSON_CODEC(ConnectionAction);
INKCAST_JSON_CODEC(UncertainInkAction);

#undef INKCAST_JSON_CODEC

template <TypeTagged... Alternatives>
void to_json(Json& json, const std::variant<Alternatives...>& value) {
  std::visit(
      [&json](const auto& alternative) {
        json = alternative;
        json["type"] = std::decay_t<decltype(alternative)>::type_tag;
      },
      value);
}

template <TypeTagged... Alternatives>
void from_json(const Json& json, std::variant<Alternatives...>& value) {
  if (!json.is_object() || !json.contains("type") || !json["type"].is_string()) {
    throw ProtocolError("a message needs a string 'type' field");
  }
  const auto type = json["type"].get<std::string>();
  Json fields = json;
  fields.erase("type");
  const bool known = ((Alternatives::type_tag == type ? (value = fields.get<Alternatives>(), true) : false) || ...);
  if (!known) {
    throw ProtocolError("unknown type '" + type + "'");
  }
}

}  // namespace inkcast::protocol
