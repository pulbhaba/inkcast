#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "interpret/model_api.hpp"

namespace inkcast::interpret {

/** Anthropic's Messages API (`POST /v1/messages`), with structured output. */
class AnthropicApi final : public ModelApi {
 public:
  AnthropicApi(std::string api_key, std::string model);

  [[nodiscard]] ApiRequest request(const InterpretInput& input) const override;
  [[nodiscard]] std::vector<protocol::AiAction> parse_response(std::string_view body) const override;
  [[nodiscard]] std::string error_message(int status, std::string_view body) const override;

 private:
  std::string api_key_;
  std::string model_;
};

}  // namespace inkcast::interpret
