#include <algorithm>
#include <string>

#include "protocol/json_codec.hpp"

namespace inkcast::protocol {

ObjectReader::ObjectReader(const Json& json, std::string_view what) : json_(json), what_(what) {
  if (!json.is_object()) {
    fail("expected a JSON object");
  }
}

const Json& ObjectReader::field(std::string_view key) {
  const auto found = json_.find(key);
  if (found == json_.end()) {
    fail("missing field '" + std::string(key) + "'");
  }
  read_.emplace(key);
  return *found;
}

std::int64_t ObjectReader::integer(std::string_view key, std::int64_t minimum) {
  const Json& value = field(key);
  if (!value.is_number_integer() || value.get<std::int64_t>() < minimum) {
    fail("'" + std::string(key) + "' must be an integer of at least " + std::to_string(minimum));
  }
  return value.get<std::int64_t>();
}

double ObjectReader::number(std::string_view key) {
  const Json& value = field(key);
  if (!value.is_number()) {
    fail("'" + std::string(key) + "' must be a number");
  }
  return value.get<double>();
}

std::optional<double> ObjectReader::optional_number(std::string_view key) {
  return json_.contains(key) ? std::optional<double>(number(key)) : std::nullopt;
}

std::string ObjectReader::text(std::string_view key) {
  auto value = field(key).get<std::string>();
  if (value.empty()) {
    fail("'" + std::string(key) + "' must not be empty");
  }
  return value;
}

void ObjectReader::expect(std::string_view key, std::string_view literal) {
  // Compared as a string: `Json != std::string_view` is ambiguous under MSVC 19.52, which can convert either side.
  const Json& value = field(key);
  if (!value.is_string() || value.get_ref<const std::string&>() != literal) {
    fail("'" + std::string(key) + "' must be \"" + std::string(literal) + "\"");
  }
}

void ObjectReader::finish() const {
  for (const auto& [key, value] : json_.items()) {
    if (!read_.contains(key)) {
      fail("unknown field '" + key + "'");
    }
  }
}

void ObjectReader::fail(const std::string& problem) const { throw ProtocolError(what_ + ": " + problem); }

void check_id(const std::string& value) {
  constexpr std::size_t max_length = 64;
  const auto allowed = [](char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
  };
  if (value.empty() || value.size() > max_length) {
    throw ProtocolError("an id must be 1 to 64 characters long");
  }
  if (!std::ranges::all_of(value, allowed)) {
    throw ProtocolError("id '" + value + "' may only use A-Z, a-z, 0-9, '_' and '-'");
  }
}

}  // namespace inkcast::protocol
