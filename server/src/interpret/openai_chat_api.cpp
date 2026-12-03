#include "interpret/openai_chat_api.hpp"

#include <iostream>
#include <utility>

#include <nlohmann/json.hpp>

#include "interpret/answer.hpp"

namespace inkcast::interpret {
namespace {

using Json = nlohmann::json;
/** For request bodies, so the schema keeps its key order. */
using OrderedJson = nlohmann::ordered_json;

/** The string at `key` in `object`, or empty. */
std::string string_at(const Json& object, const char* key) {
  if (!object.is_object() || !object.contains(key)) {
    return {};
  }
  const auto& value = object[key];
  if (value.is_string()) {
    return value.get<std::string>();
  }
  return value.is_number() ? value.dump() : std::string{};
}

}  // namespace

OpenAiChatApi::OpenAiChatApi(std::string api_key, std::string model, std::string provider, std::string effort)
    : api_key_(std::move(api_key)), model_(std::move(model)), provider_(std::move(provider)), effort_(std::move(effort)) {}

ApiRequest OpenAiChatApi::request(const InterpretInput& input) const {
  const OrderedJson user = OrderedJson::array({
      {{"type", "text"}, {"text", describe_frame(input)}},
      {{"type", "image_url"}, {"image_url", {{"url", "data:image/jpeg;base64," + base64(input.marked_jpeg)}}}},
  });
  // No token limit or sampling settings: their names and ranges differ between models and servers,
  // and the answer is short.
  OrderedJson body = {
      {"model", model_},
      {"messages", OrderedJson::array({{{"role", "system"}, {"content", system_prompt}}, {{"role", "user"}, {"content", user}}})},
      {"response_format",
       {{"type", "json_schema"}, {"json_schema", {{"name", "inkcast_actions"}, {"strict", true}, {"schema", answer_schema()}}}}},
  };
  // A reasoning model left to its default effort can think for half a minute over one page.
  if (!effort_.empty()) {
    body["reasoning_effort"] = effort_;
  }
  Headers headers;
  if (!api_key_.empty()) {
    headers.emplace_back("Authorization", "Bearer " + api_key_);
  }
  return {.path = "/chat/completions", .headers = std::move(headers), .body = body.dump()};
}

std::vector<protocol::AiAction> OpenAiChatApi::parse_response(std::string_view body) const {
  const Json response = Json::parse(body, nullptr, false);
  if (!response.is_object() || !response.contains("choices") || !response["choices"].is_array() ||
      response["choices"].empty() || !response["choices"][0].is_object()) {
    throw InterpretError("unexpected response from " + provider_ + ": " + std::string(body.substr(0, 200)));
  }
  const auto& choice = response["choices"][0];
  const std::string finish_reason = string_at(choice, "finish_reason");
  const Json message = choice.contains("message") ? choice["message"] : Json::object();
  if (const auto refusal = string_at(message, "refusal"); !refusal.empty()) {
    throw InterpretError(provider_ + " declined to interpret the frame: " + refusal);
  }
  if (finish_reason == "content_filter") {
    throw InterpretError(provider_ + " declined to interpret the frame (content filter)");
  }
  if (finish_reason == "length") {
    throw InterpretError(provider_ + "'s answer was cut off at its token limit");
  }
  if (!message.contains("content") || !message["content"].is_string()) {
    throw InterpretError(provider_ + "'s answer has no text");
  }
  return parse_answer(message["content"].get<std::string>(), provider_);
}

bool OpenAiChatApi::adapt_to_error(int status, std::string_view body) {
  if (status != 400 || effort_.empty() || body.find("reasoning_effort") == std::string_view::npos) {
    return false;
  }
  std::clog << "inkcast: " << model_ << " won't take reasoning_effort " << effort_ << "; asking without it\n";
  effort_.clear();
  return true;
}

std::string OpenAiChatApi::error_message(int status, std::string_view body) const {
  std::string message = provider_ + " answered HTTP " + std::to_string(status);
  Json response = Json::parse(body, nullptr, false);
  // Gemini's compatible endpoint wraps its error in a list.
  if (response.is_array() && !response.empty()) {
    response = response[0];
  }
  if (response.is_object() && response.contains("error")) {
    const auto& error = response["error"];
    if (error.is_string()) {
      return message + ": " + error.get<std::string>();
    }
    std::string kind = string_at(error, "type");
    if (kind.empty()) {
      kind = string_at(error, "status");
    }
    if (kind.empty()) {
      kind = string_at(error, "code");
    }
    if (!kind.empty()) {
      message += " " + kind;
    }
    if (const auto text = string_at(error, "message"); !text.empty()) {
      message += ": " + text;
    }
  } else if (!body.empty()) {
    message += ": " + std::string(body.substr(0, 200));
  }
  return message;
}

}  // namespace inkcast::interpret
