#include "interpret/model_interpreter.hpp"

#include <algorithm>
#include <charconv>
#include <thread>
#include <utility>

#include <boost/asio/error.hpp>
#include <boost/asio/ssl/error.hpp>
#include <boost/system/system_error.hpp>

namespace inkcast::interpret {
namespace {

/** A larger `retry-after` is waited only this long, so a frame never blocks the session for minutes. */
constexpr std::chrono::seconds longest_retry_wait{60};

}  // namespace

bool is_retryable_status(int status) {
  return status == 429 || status == 500 || status == 502 || status == 503 || status == 504 || status == 529;
}

std::chrono::seconds retry_delay(std::string_view retry_after, int retry) {
  int seconds = 0;
  const auto* end = retry_after.data() + retry_after.size();
  const auto [last, error] = std::from_chars(retry_after.data(), end, seconds);
  if (!retry_after.empty() && error == std::errc{} && last == end && seconds >= 0) {
    return std::min(std::chrono::seconds(seconds), longest_retry_wait);
  }
  return std::chrono::seconds(1) * (1 << std::clamp(retry, 0, 5));
}

ModelInterpreter::ModelInterpreter(std::unique_ptr<ModelApi> api, ModelInterpreterOptions options)
    : api_(std::move(api)), options_(std::move(options)) {}

std::vector<protocol::AiAction> ModelInterpreter::interpret(const InterpretInput& input) {
  ApiRequest request = api_->request(input);
  for (int retry = 0;; ++retry) {
    std::string failure;
    std::string retry_after;
    try {
      const HttpResult response = client_.post(options_.base, request.path, request.headers, request.body, options_.timeout);
      if (response.status == 200) {
        return api_->parse_response(response.body);
      }
      if (api_->adapt_to_error(response.status, response.body)) {
        request = api_->request(input);
        --retry;
        continue;
      }
      failure = api_->error_message(response.status, response.body);
      if (!is_retryable_status(response.status)) {
        throw InterpretError(failure);
      }
      retry_after = response.retry_after;
    } catch (const boost::system::system_error& error) {
      failure = "can't reach " + options_.base.host + ": " + error.code().message();
      // A certificate that doesn't verify won't verify on a second try either.
      if (error.code().category() == boost::asio::error::get_ssl_category()) {
        throw InterpretError(failure);
      }
    }
    if (retry >= options_.max_retries) {
      throw InterpretError(failure);
    }
    std::this_thread::sleep_for(retry_delay(retry_after, retry));
  }
}

}  // namespace inkcast::interpret
