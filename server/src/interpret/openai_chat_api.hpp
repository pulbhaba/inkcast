#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "interpret/model_api.hpp"

namespace inkcast::interpret {

/**
 * OpenAI's Chat Completions API (`POST <base>/chat/completions`), which many providers also speak:
 * OpenAI itself, Google Gemini's OpenAI-compatible endpoint, OpenRouter, Ollama, LM Studio, vLLM and
 * others. It asks for strict JSON-schema output; the answer is checked against the protocol anyway, for
 * servers that ignore the schema.
 */
class OpenAiChatApi final : public ModelApi {
 public:
  /**
   * `api_key` may be empty, for local servers that need none. `provider` names the API in errors.
   * `effort` is sent as `reasoning_effort` unless empty; a model that rejects it is asked without it.
   */
  OpenAiChatApi(std::string api_key, std::string model, std::string provider, std::string effort = {});

  [[nodiscard]] ApiRequest request(const InterpretInput& input) const override;
  [[nodiscard]] std::vector<protocol::AiAction> parse_response(std::string_view body) const override;
  [[nodiscard]] std::string error_message(int status, std::string_view body) const override;
  [[nodiscard]] bool adapt_to_error(int status, std::string_view body) override;

 private:
  std::string api_key_;
  std::string model_;
  std::string provider_;
  std::string effort_;
};

}  // namespace inkcast::interpret
