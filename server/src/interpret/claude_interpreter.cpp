#include "interpret/claude_interpreter.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <utility>
#include <variant>

#include <boost/asio/awaitable.hpp>
#include <boost/asio/cancel_after.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/this_coro.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/asio/use_future.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <nlohmann/json.hpp>

#include "interpret/root_certificates.hpp"
#include "protocol/json.hpp"

namespace inkcast::interpret {
namespace {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace ssl = asio::ssl;
using tcp = asio::ip::tcp;
using Json = nlohmann::json;

constexpr std::string_view api_version = "2026-10-21";
/** Generous: the answer is a short list, and adaptive thinking spends from the same budget. */
constexpr int max_tokens = 8000;
/** A larger `retry-after` is waited only this long, so a frame never blocks the session for minutes. */
constexpr std::chrono::seconds longest_retry_wait{60};

constexpr std::string_view system_prompt =
    R"(You read a photo of a hand-drawn diagram on paper. Each piece of new ink has a numbered box drawn around it. Say what the new ink is, as a list of actions.

Rules:
- Name new ink only by its region number, as a string such as "4", and things already on the board only by their object id. Never give coordinates, sizes or positions: code places everything.
- Put every region number in exactly one action.
- shape: regions that draw a rectangle, ellipse or diamond. "text" is the words written inside it, or null.
- text: handwriting that is not part of a new shape, exactly as written. Use it for words written inside an existing shape too.
- connection: a line, or an arrow when it has an arrowhead. "from" is the tail end and "to" the head end; each names the new region or existing object it touches, or is null when it touches nothing.
- uncertainInk: anything you cannot read or identify with confidence. Use it rather than guess.
- Ink without a numbered box is already on the board: don't describe it again.)";

/** Standard base64 without line breaks, as the API wants image data. */
std::string base64(const image::Bytes& bytes) {
  constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((bytes.size() + 2) / 3 * 4);
  for (std::size_t i = 0; i < bytes.size(); i += 3) {
    const std::size_t left = bytes.size() - i;
    const std::uint32_t chunk = (std::uint32_t{bytes[i]} << 16) | (left > 1 ? std::uint32_t{bytes[i + 1]} << 8 : 0U) |
                                (left > 2 ? std::uint32_t{bytes[i + 2]} : 0U);
    out += alphabet[(chunk >> 18) & 0x3FU];
    out += alphabet[(chunk >> 12) & 0x3FU];
    out += left > 1 ? alphabet[(chunk >> 6) & 0x3FU] : '=';
    out += left > 2 ? alphabet[chunk & 0x3FU] : '=';
  }
  return out;
}

Json string_array() { return Json{{"type", "array"}, {"items", {{"type", "string"}}}}; }

/** An object with exactly these properties, all required, as structured outputs needs. */
Json strict_object(const std::string& type_tag, Json properties) {
  properties["type"] = Json{{"const", type_tag}};
  Json required = Json::array();
  for (const auto& [name, schema] : properties.items()) {
    required.push_back(name);
  }
  return Json{{"type", "object"}, {"properties", std::move(properties)}, {"required", std::move(required)},
              {"additionalProperties", false}};
}

/**
 * The answer's JSON schema, matching the protocol's AiAction JSON. It has no length or count limits,
 * which structured outputs doesn't support; the protocol parser checks those.
 */
Json answer_schema() {
  const Json end = {{"anyOf", Json::array({strict_object("region", {{"regionId", {{"type", "string"}}}}),
                                           strict_object("object", {{"objectId", {{"type", "string"}}}}),
                                           {{"type", "null"}}})}};
  const Json actions = Json::array({
      strict_object("shape", {{"regionIds", string_array()},
                              {"kind", {{"enum", {"rectangle", "ellipse", "diamond"}}}},
                              {"text", {{"anyOf", Json::array({{{"type", "string"}}, {{"type", "null"}}})}}}}),
      strict_object("text", {{"regionIds", string_array()}, {"text", {{"type", "string"}}}}),
      strict_object("connection", {{"regionIds", string_array()},
                                   {"kind", {{"enum", {"arrow", "line"}}}},
                                   {"from", end},
                                   {"to", end}}),
      strict_object("uncertainInk", {{"regionIds", string_array()}}),
  });
  return Json{{"type", "object"},
              {"properties", {{"actions", {{"type", "array"}, {"items", {{"anyOf", actions}}}}}}},
              {"required", Json::array({"actions"})},
              {"additionalProperties", false}};
}

std::string describe_frame(const InterpretInput& input) {
  std::string text =
      "New regions, numbered as in the image. Each box is x, y, width, height in the original page's pixels, "
      "to show where it is; answer with the numbers only.\n";
  for (const auto& region : input.regions) {
    text += "- region " + std::to_string(region.number) + ": " + std::to_string(region.box.x) + ", " +
            std::to_string(region.box.y) + ", " + std::to_string(region.box.width) + ", " +
            std::to_string(region.box.height) + "\n";
  }
  // The board's JSON is the browser's initialState message without its envelope.
  const auto message = protocol::serialise(protocol::BrowserMessage{protocol::InitialStateMessage{.board = input.board}});
  text += "\nThe board before this frame:\n" + Json::parse(message).at("board").dump();
  return text;
}

struct HttpResult {
  int status = 0;
  std::string retry_after;
  std::string body;
};

asio::awaitable<HttpResult> post(ssl::context& tls, ClaudeOptions options, std::string body) {
  const auto executor = co_await asio::this_coro::executor;
  tcp::resolver resolver(executor);
  const auto endpoints =
      co_await resolver.async_resolve(options.host, "443", asio::cancel_after(options.timeout, asio::use_awaitable));

  beast::ssl_stream<beast::tcp_stream> stream(executor, tls);
  if (SSL_set_tlsext_host_name(stream.native_handle(), options.host.c_str()) != 1) {
    throw beast::system_error(static_cast<int>(::ERR_get_error()), asio::error::get_ssl_category());
  }
  stream.set_verify_mode(ssl::verify_peer);
  stream.set_verify_callback(ssl::host_name_verification(options.host));

  // One deadline for everything after the lookup.
  beast::get_lowest_layer(stream).expires_after(options.timeout);
  co_await beast::get_lowest_layer(stream).async_connect(endpoints, asio::use_awaitable);
  co_await stream.async_handshake(ssl::stream_base::client, asio::use_awaitable);

  beast::http::request<beast::http::string_body> request{beast::http::verb::post, "/v1/messages", 11};
  request.set(beast::http::field::host, options.host);
  request.set(beast::http::field::user_agent, "inkcast/" INKCAST_VERSION);
  request.set(beast::http::field::content_type, "application/json");
  request.set("x-api-key", options.api_key);
  request.set("anthropic-version", api_version);
  request.body() = std::move(body);
  request.prepare_payload();
  co_await beast::http::async_write(stream, request, asio::use_awaitable);

  beast::flat_buffer buffer;
  beast::http::response<beast::http::string_body> response;
  co_await beast::http::async_read(stream, buffer, response, asio::use_awaitable);

  // No TLS close_notify: the answer is complete, and waiting for the server's would only add latency.
  beast::error_code ignored;
  beast::get_lowest_layer(stream).socket().close(ignored);
  co_return HttpResult{.status = static_cast<int>(response.result_int()),
                       .retry_after = std::string(response["retry-after"]),
                       .body = std::move(response.body())};
}

}  // namespace

std::string claude_request_body(const InterpretInput& input, std::string_view model) {
  const Json image = {{"type", "image"},
                      {"source", {{"type", "base64"}, {"media_type", "image/jpeg"}, {"data", base64(input.marked_jpeg)}}}};
  const Json text = {{"type", "text"}, {"text", describe_frame(input)}};
  const Json body = {
      {"model", model},
      {"max_tokens", max_tokens},
      {"system", system_prompt},
      {"messages", Json::array({{{"role", "user"}, {"content", Json::array({image, text})}}})},
      {"output_config", {{"effort", "low"}, {"format", {{"type", "json_schema"}, {"schema", answer_schema()}}}}},
  };
  return body.dump();
}

std::vector<protocol::AiAction> parse_claude_response(std::string_view body) {
  Json answer;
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
    answer = Json::parse(text_block->at("text").get_ref<const std::string&>());
  } catch (const Json::exception& error) {
    throw InterpretError(std::string("unexpected response from the Claude API: ") + error.what());
  }

  if (!answer.is_object() || answer.size() != 1 || !answer.contains("actions") || !answer["actions"].is_array()) {
    throw InterpretError("Claude's answer is not an object with just an 'actions' list: " + answer.dump());
  }
  std::vector<protocol::AiAction> actions;
  for (const auto& item : answer["actions"]) {
    auto parsed = protocol::parse<protocol::AiAction>(item.dump());
    if (const auto* error = std::get_if<protocol::ParseError>(&parsed)) {
      throw InterpretError("Claude's action " + item.dump() + " breaks the protocol: " + error->message);
    }
    actions.push_back(std::get<protocol::AiAction>(std::move(parsed)));
  }
  return actions;
}

std::string claude_error_message(int status, std::string_view body) {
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

bool is_retryable_status(int status) { return status == 429 || status == 500 || status == 529; }

std::chrono::seconds retry_delay(std::string_view retry_after, int retry) {
  int seconds = 0;
  const auto* end = retry_after.data() + retry_after.size();
  const auto [last, error] = std::from_chars(retry_after.data(), end, seconds);
  if (!retry_after.empty() && error == std::errc{} && last == end && seconds >= 0) {
    return std::min(std::chrono::seconds(seconds), longest_retry_wait);
  }
  return std::chrono::seconds(1) * (1 << std::clamp(retry, 0, 5));
}

struct ClaudeInterpreter::Tls {
  ssl::context context{ssl::context::tls_client};
};

ClaudeInterpreter::ClaudeInterpreter(ClaudeOptions options)
    : options_(std::move(options)), tls_(std::make_unique<Tls>()) {
  tls_->context.set_verify_mode(ssl::verify_peer);
  load_root_certificates(tls_->context);
}

ClaudeInterpreter::~ClaudeInterpreter() = default;

std::vector<protocol::AiAction> ClaudeInterpreter::interpret(const InterpretInput& input) {
  const std::string body = claude_request_body(input, options_.model);
  for (int retry = 0;; ++retry) {
    std::string failure;
    std::string retry_after;
    try {
      asio::io_context io;
      auto result = asio::co_spawn(io, post(tls_->context, options_, body), asio::use_future);
      io.run();
      const HttpResult response = result.get();
      if (response.status == 200) {
        return parse_claude_response(response.body);
      }
      failure = claude_error_message(response.status, response.body);
      if (!is_retryable_status(response.status)) {
        throw InterpretError(failure);
      }
      retry_after = response.retry_after;
    } catch (const boost::system::system_error& error) {
      failure = "can't reach " + options_.host + ": " + error.code().message();
      // A certificate that doesn't verify won't verify on a second try either.
      if (error.code().category() == asio::error::get_ssl_category()) {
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
