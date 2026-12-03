#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "interpret/http_client.hpp"
#include "interpret/model_api.hpp"
#include "interpret/vision_interpreter.hpp"

namespace inkcast::interpret {

struct ModelInterpreterOptions {
  /** The API's base URL, such as `https://api.openai.com/v1`. */
  Url base;
  /** For one attempt, from looking up the host to the last byte of the answer. */
  std::chrono::seconds timeout{60};
  /** Further attempts after a rate limit, an overload, a server error or a network failure. */
  int max_retries = 2;
};

/** Rate limits, server errors and overloads pass; a bad request or a bad key doesn't. */
[[nodiscard]] bool is_retryable_status(int status);

/** How long to wait before retry number `retry` (0 first): the `retry-after` header's seconds if usable, else a backoff. */
[[nodiscard]] std::chrono::seconds retry_delay(std::string_view retry_after, int retry);

/** Asks a model over HTTP(S), one blocking call per frame, with retries; `api` says how to talk to it. */
class ModelInterpreter final : public VisionInterpreter {
 public:
  ModelInterpreter(std::unique_ptr<ModelApi> api, ModelInterpreterOptions options);

  [[nodiscard]] std::vector<protocol::AiAction> interpret(const InterpretInput& input) override;

 private:
  std::unique_ptr<ModelApi> api_;
  ModelInterpreterOptions options_;
  HttpClient client_;
};

}  // namespace inkcast::interpret
