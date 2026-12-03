#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "interpret/vision_interpreter.hpp"

namespace inkcast::interpret {

struct ClaudeOptions {
  std::string api_key;
  std::string model = "claude-haiku-5-5";
  std::string host = "api.anthropic.com";
  /** For one attempt, from looking up the host to the last byte of the answer. */
  std::chrono::seconds timeout{30};
  /** Further attempts after a rate limit, an overload, a server error or a network failure. */
  int max_retries = 2;
};

/** The `/v1/messages` request body for one frame. */
[[nodiscard]] std::string claude_request_body(const InterpretInput& input, std::string_view model);

/**
 * The actions in a successful response's body. Throws `InterpretError` when the model refused or ran
 * out of tokens, or its answer doesn't parse as protocol actions.
 */
[[nodiscard]] std::vector<protocol::AiAction> parse_claude_response(std::string_view body);

/** A failed response's status and the API's own error message, for an `InterpretError`. */
[[nodiscard]] std::string claude_error_message(int status, std::string_view body);

/** Rate limits, server errors and overloads pass; a bad request or a bad key doesn't. */
[[nodiscard]] bool is_retryable_status(int status);

/** How long to wait before retry number `retry` (0 first): the `retry-after` header's seconds if usable, else a backoff. */
[[nodiscard]] std::chrono::seconds retry_delay(std::string_view retry_after, int retry);

/** Asks Claude over HTTPS, one blocking call per frame. */
class ClaudeInterpreter final : public VisionInterpreter {
 public:
  explicit ClaudeInterpreter(ClaudeOptions options);
  ~ClaudeInterpreter() override;
  ClaudeInterpreter(const ClaudeInterpreter&) = delete;
  ClaudeInterpreter& operator=(const ClaudeInterpreter&) = delete;

  [[nodiscard]] std::vector<protocol::AiAction> interpret(const InterpretInput& input) override;

 private:
  struct Tls;

  ClaudeOptions options_;
  /** The TLS context with the system's root certificates, loaded once. */
  std::unique_ptr<Tls> tls_;
};

}  // namespace inkcast::interpret
