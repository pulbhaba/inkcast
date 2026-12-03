#include "interpret/anthropic_api.hpp"

#include <algorithm>
#include <utility>

#include <nlohmann/json.hpp>

#include "interpret/answer.hpp"

namespace inkcast::interpret {
namespace {

using Json = nlohmann::json;
/** For request bodies, so the schema keeps its key order. */
using OrderedJson = nlohmann::ordered_json;

constexpr std::string_view api_version = "2026-10-21";
/** Generous: the answer is a short list, and adaptive thinking spends from the same budget. */
constexpr int max_tokens = 8000;

}  // namespace

AnthropicApi::AnthropicApi(std::string api_key, std::string model, std::string effort)
    : api_key_(std::move(api_key)), model_(std::move(model)), effort_(effort.empty() ? "low" : std::move(effort)) {}

ApiRequest AnthropicApi::request(const InterpretInput& input) const {
  const OrderedJson image = {
      {"type", "image"},
      {"source", {{"type", "base64"}, {"media_type", "image/jpeg"}, {"data", base64(input.marked_jpeg)}}}};
  const OrderedJson text = {{"type", "text"}, {"text", describe_frame(input)}};
  const OrderedJson body = {
      {"model", model_},
      {"max_tokens", max_tokens},
      {"system", system_prompt},
      {"messages", OrderedJson::array({{{"role", "user"}, {"content", OrderedJson::array({image, text})}}})},
      {"output_config", {{"effort", effort_}, {"format", {{"type", "json_schema"}, {"schema", answer_schema()}}}}},
  };
  return {.path = "/v1/messages",
          .headers = {{"x-api-key", api_key_}, {"anthropic-version", std::string(api_version)}},
          .body = body.dump()};
}

std::vector<protocol::AiAction> AnthropicApi::parse_response(std::string_view body) const {
  std::string text;
  try {
    const Json response = Json::parse(body);
    const auto& stop_reason = response.at("stop_reason").get_ref<const std::string&>();
    if (stop_reason == "refusal") {
      std::string reason = "Claude declined to interpret the frame";
      const auto details = response.find("stop_details");
      if (details != response.end() && details->is_object() && details->contains("explanation") &&
          (*details)["explanation"].is_string()) {
        reason += ": " + (*details)["explanation"].get<std::string>();
      }
      throw InterpretError(reason);
    }
    if (stop_reason == "max_tokens") {
      throw InterpretError("Claude's answer was cut off at max_tokens");
    }
    if (stop_reason != "end_turn") {
      throw InterpretError("Claude stopped for an unexpected reason: " + stop_reason);
    }
    // Thinking blocks come first; the answer is the text block.
    const auto& content = response.at("content");
    const auto text_block = std::find_if(content.begin(), content.end(), [](const Json& block) {
      return block.is_object() && block.contains("type") && block["type"].is_string() &&
             block["type"].get_ref<const std::string&>() == "text";
    });
    if (text_block == content.end()) {
      throw InterpretError("Claude's answer has no text block");
    }
    text = text_block->at("text").get<std::string>();
  } catch (const Json::exception& error) {
    throw InterpretError(std::string("unexpected response from the Claude API: ") + error.what());
  }
  return parse_answer(text, "Claude");
}

std::string AnthropicApi::error_message(int status, std::string_view body) const {
  std::string message = "the Claude API answered HTTP " + std::to_string(status);
  const Json response = Json::parse(body, nullptr, false);
  if (response.is_object() && response.contains("error") && response["error"].is_object()) {
    const auto& error = response["error"];
    if (error.contains("type") && error["type"].is_string()) {
      message += " " + error["type"].get<std::string>();
    }
    if (error.contains("message") && error["message"].is_string()) {
      message += ": " + error["message"].get<std::string>();
    }
  } else if (!body.empty()) {
    message += ": " + std::string(body.substr(0, 200));
  }
  return message;
}

}  // namespace inkcast::interpret
