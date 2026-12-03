#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace inkcast::interpret {

/** Where a model API lives: `https://api.openai.com/v1`, say, or `http://localhost:11434/v1`. */
struct Url {
  bool secure = true;
  std::string host;
  std::uint16_t port = 443;
  /** The path before each endpoint's own, without a trailing slash; empty for the root. */
  std::string path;
};

/** An `http` or `https` URL with a host, optional port and optional path; nothing else. */
[[nodiscard]] std::optional<Url> parse_url(std::string_view text);

struct HttpResult {
  int status = 0;
  std::string retry_after;
  std::string body;
};

using Headers = std::vector<std::pair<std::string, std::string>>;

/** Posts JSON to model APIs, over TLS with the system's root certificates or plain HTTP. Blocking. */
class HttpClient {
 public:
  HttpClient();
  ~HttpClient();
  HttpClient(const HttpClient&) = delete;
  HttpClient& operator=(const HttpClient&) = delete;

  /**
   * Posts `body` to `base.path + path`. `timeout` covers one call, from looking up the host to the
   * last byte of the answer. Throws `boost::system::system_error` when the server can't be reached.
   */
  [[nodiscard]] HttpResult post(const Url& base, std::string_view path, const Headers& headers, std::string body,
                                std::chrono::seconds timeout);

 private:
  struct Tls;
  /** The TLS context with the system's root certificates, loaded once. */
  std::unique_ptr<Tls> tls_;
};

}  // namespace inkcast::interpret
