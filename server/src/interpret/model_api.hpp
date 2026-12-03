#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "interpret/http_client.hpp"
#include "interpret/vision_interpreter.hpp"
#include "protocol/ai_action.hpp"

namespace inkcast::interpret {

/** One call to a model API: the endpoint's path after the base URL, extra headers, and the JSON body. */
struct ApiRequest {
  std::string path;
  Headers headers;
  std::string body;
};

/**
 * The wire format of one family of model APIs: how to ask about a frame and how to read the answer.
 * Adding a provider whose API isn't Anthropic's or OpenAI's Chat Completions means adding one of these.
 * The prompt, the answer schema and the answer's parsing are shared (see answer.hpp).
 */
class ModelApi {
 public:
  virtual ~ModelApi() = default;

  /** The request for one frame. */
  [[nodiscard]] virtual ApiRequest request(const InterpretInput& input) const = 0;

  /**
   * The actions in a successful (HTTP 200) response's body. Throws `InterpretError` when the model
   * refused or ran out of tokens, or its answer doesn't parse as protocol actions.
   */
  [[nodiscard]] virtual std::vector<protocol::AiAction> parse_response(std::string_view body) const = 0;

  /** A failed response's status and the API's own error message, for an `InterpretError`. */
  [[nodiscard]] virtual std::string error_message(int status, std::string_view body) const = 0;

  /**
   * Called with a failed response: true when the API changed its requests to avoid the failure (it
   * dropped a setting the model rejects, say), so the call is worth making again at once.
   */
  [[nodiscard]] virtual bool adapt_to_error(int /*status*/, std::string_view /*body*/) { return false; }
};

}  // namespace inkcast::interpret
