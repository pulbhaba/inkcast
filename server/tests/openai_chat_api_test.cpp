#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <variant>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "interpret/openai_chat_api.hpp"

namespace {

namespace fs = std::filesystem;
namespace interpret = inkcast::interpret;
namespace protocol = inkcast::protocol;
using Json = nlohmann::json;

std::string recorded(std::string_view name) {
  std::ifstream stream(fs::path{INKCAST_TEST_DATA_DIR} / "openai" / name, std::ios::binary);
  std::ostringstream content;
  content << stream.rdbuf();
  return content.str();
}

interpret::InterpretInput sample_input() {
  protocol::Board board;
  board.objects.push_back(protocol::ShapeObject{.id = {"obj-2"}, .kind = protocol::ShapeKind::ellipse,
                                                .box = {10, 20, 100, 50}, .text = "DB", .region_ids = {{"1"}}, .rotation = 0});
  return {.marked_jpeg = {0xFF, 0xD8, 0xFF, 0xE0}, .regions = {{.number = 4, .box = {120, 80, 300, 140}, .pixel_count = 900, .ink = {}, .inside_of = {}}},
          .new_ink = {}, .board = board};
}

const interpret::OpenAiChatApi api{"sk-test", "gpt-test", "OpenAI"};

std::string error_of(std::string_view body) {
  try {
    (void)api.parse_response(body);
  } catch (const interpret::InterpretError& error) {
    return error.what();
  }
  return {};
}

/** Calls `visit` on every schema object inside `schema`. */
void each_schema(const Json& schema, const std::function<void(const Json&)>& visit) {
  if (schema.is_object()) {
    visit(schema);
    for (const auto& [key, value] : schema.items()) {
      if (key == "properties") {
        for (const auto& [name, property] : value.items()) {
          each_schema(property, visit);
        }
      } else if (key == "items") {
        each_schema(value, visit);
      } else if (key == "anyOf") {
        for (const auto& alternative : value) {
          each_schema(alternative, visit);
        }
      }
    }
  }
}

}  // namespace

TEST_CASE("the request goes to chat/completions with a bearer key, or none for a local server") {
  const auto request = api.request(sample_input());
  CHECK(request.path == "/chat/completions");
  CHECK(request.headers == interpret::Headers{{"Authorization", "Bearer sk-test"}});
  CHECK(interpret::OpenAiChatApi("", "llava", "Ollama").request(sample_input()).headers.empty());
}

TEST_CASE("the request carries the model, the prompt, the image as a data URL, the regions, the board and the schema") {
  const auto body = Json::parse(api.request(sample_input()).body);
  CHECK(body["model"].get<std::string>() == "gpt-test");
  REQUIRE(body["messages"].size() == 2);
  CHECK(body["messages"][0]["role"].get<std::string>() == "system");
  CHECK(body["messages"][0]["content"].get<std::string>().find("region number") != std::string::npos);

  const auto& user = body["messages"][1];
  CHECK(user["role"].get<std::string>() == "user");
  REQUIRE(user["content"].size() == 2);
  const auto& text = user["content"][0]["text"].get_ref<const std::string&>();
  CHECK(text.find("region 4: 120, 80, 300, 140") != std::string::npos);
  CHECK(text.find("\"obj-2\"") != std::string::npos);
  CHECK(user["content"][1]["type"].get<std::string>() == "image_url");
  CHECK(user["content"][1]["image_url"]["url"].get<std::string>() == "data:image/jpeg;base64,/9j/4A==");

  const auto& format = body["response_format"];
  CHECK(format["type"].get<std::string>() == "json_schema");
  CHECK(format["json_schema"]["strict"].get<bool>());
  CHECK(format["json_schema"]["schema"]["required"] == Json::array({"actions"}));

  // Settings whose names and ranges differ between models are left out.
  for (const auto* left_out : {"max_tokens", "max_completion_tokens", "temperature", "top_p"}) {
    CHECK_FALSE(body.contains(left_out));
  }
}

TEST_CASE("the schema meets strict mode: every object closed and fully required, every enum typed") {
  const auto body = Json::parse(api.request(sample_input()).body);
  each_schema(body["response_format"]["json_schema"]["schema"], [](const Json& schema) {
    CHECK_FALSE(schema.contains("const"));
    if (schema.contains("enum")) {
      CHECK(schema["type"].get<std::string>() == "string");
    }
    if (schema.value("type", Json()) == "object") {
      CHECK(schema["additionalProperties"] == false);
      CHECK(schema["required"].size() == schema["properties"].size());
    }
  });
}

TEST_CASE("each action's type comes first in the schema, so a model says what the ink is before which regions") {
  const auto body = nlohmann::ordered_json::parse(api.request(sample_input()).body);
  for (const auto& alternative : body["response_format"]["json_schema"]["schema"]["properties"]["actions"]["items"]["anyOf"]) {
    CHECK(alternative["properties"].begin().key() == "type");
    CHECK(alternative["required"][0] == "type");
  }
}

TEST_CASE("an answer's message content is parsed into actions, with or without a code fence") {
  const auto actions = api.parse_response(recorded("answer.json"));
  REQUIRE(actions.size() == 3);
  CHECK(std::get<protocol::ShapeAction>(actions[0]).text == "API Gateway");
  CHECK(std::get<protocol::ObjectEnd>(*std::get<protocol::ConnectionAction>(actions[1]).to).object_id.value == "obj-2");
  CHECK(std::holds_alternative<protocol::UncertainInkAction>(actions[2]));

  const auto fenced = api.parse_response(recorded("fenced.json"));
  REQUIRE(fenced.size() == 1);
  CHECK(std::get<protocol::TextAction>(fenced[0]).text == "DB");
}

TEST_CASE("a refusal, a cut-off answer and an answer off the protocol are errors that name the provider") {
  CHECK(error_of(recorded("refusal.json")).find("OpenAI declined") != std::string::npos);
  CHECK(error_of(recorded("refusal.json")).find("can't help") != std::string::npos);
  CHECK(error_of(recorded("length.json")).find("cut off") != std::string::npos);
  CHECK(error_of(R"({"choices":[{"message":{"content":"{}"},"finish_reason":"stop"}]})").find("actions") != std::string::npos);
  CHECK(error_of(R"({"choices":[{"message":{"content":"a rectangle"},"finish_reason":"stop"}]})").find("not JSON") !=
        std::string::npos);
  CHECK(error_of(R"({"choices":[{"finish_reason":"content_filter","message":{"content":null}}]})").find("declined") !=
        std::string::npos);
  CHECK_FALSE(error_of("not json").empty());
  CHECK_FALSE(error_of(R"({"choices":[]})").empty());
}

TEST_CASE("an error response names the status and the API's message, from OpenAI or Gemini") {
  const auto openai = api.error_message(401, recorded("error.json"));
  CHECK(openai.find("OpenAI answered HTTP 401 invalid_request_error: Incorrect API key") == 0);

  const interpret::OpenAiChatApi gemini{"key", "gemini-test", "Gemini"};
  CHECK(gemini.error_message(400, recorded("gemini-error.json")) ==
        "Gemini answered HTTP 400 INVALID_ARGUMENT: API key not valid. Please pass a valid API key.");
  CHECK(api.error_message(502, "<html>Bad gateway</html>").find("Bad gateway") != std::string::npos);
  CHECK(api.error_message(500, R"({"error":"model not found"})") == "OpenAI answered HTTP 500: model not found");
}

TEST_CASE("the effort is sent as reasoning_effort, and dropped once a model rejects it") {
  interpret::OpenAiChatApi quick{"sk-test", "gpt-test", "OpenAI", "none"};
  CHECK(Json::parse(quick.request(sample_input()).body)["reasoning_effort"] == "none");
  CHECK_FALSE(Json::parse(api.request(sample_input()).body).contains("reasoning_effort"));

  CHECK_FALSE(quick.adapt_to_error(401, "bad key"));
  CHECK_FALSE(quick.adapt_to_error(400, R"({"error":{"message":"Invalid image"}})"));
  const std::string rejected =
      R"({"error":{"message":"Unsupported parameter: 'reasoning_effort' is not supported with this model.","type":"invalid_request_error"}})";
  CHECK(quick.adapt_to_error(400, rejected));
  CHECK_FALSE(Json::parse(quick.request(sample_input()).body).contains("reasoning_effort"));
  CHECK_FALSE(quick.adapt_to_error(400, rejected));
}
