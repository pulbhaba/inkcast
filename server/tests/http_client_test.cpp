#include <doctest/doctest.h>

#include "interpret/http_client.hpp"

namespace {

using inkcast::interpret::parse_url;

}  // namespace

TEST_CASE("an API URL gives the scheme, host, port and path, with default ports") {
  const auto openai = parse_url("https://api.openai.com/v1/");
  REQUIRE(openai.has_value());
  CHECK(openai->secure);
  CHECK(openai->host == "api.openai.com");
  CHECK(openai->port == 443);
  CHECK(openai->path == "/v1");

  const auto ollama = parse_url("http://localhost:11434/v1");
  REQUIRE(ollama.has_value());
  CHECK_FALSE(ollama->secure);
  CHECK(ollama->port == 11434);
  CHECK(ollama->path == "/v1");

  const auto root = parse_url("http://gpu-box");
  REQUIRE(root.has_value());
  CHECK(root->port == 80);
  CHECK(root->path.empty());

  const auto ipv6 = parse_url("http://[::1]:8080/v1");
  REQUIRE(ipv6.has_value());
  CHECK(ipv6->host == "::1");
  CHECK(ipv6->port == 8080);
}

TEST_CASE("anything but a plain http or https URL is refused") {
  for (const auto* bad : {"localhost:11434", "ftp://host", "https://", "https://:443", "http://host:", "http://host:0",
                          "http://host:99999", "http://host:port", "https://user@host", "https://host/v1?x=1", "http://[::1"}) {
    INFO(bad);
    CHECK_FALSE(parse_url(bad).has_value());
  }
}
