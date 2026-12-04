#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <variant>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "interpret/anthropic_api.hpp"
#include "interpret/answer.hpp"
#include "protocol/json.hpp"

namespace {

namespace fs = std::filesystem;
namespace interpret = inkcast::interpret;
namespace protocol = inkcast::protocol;
using Json = nlohmann::json;

std::string read_file(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  std::ostringstream content;
  content << stream.rdbuf();
  return content.str();
}

std::string recorded(std::string_view name) {
  return read_file(fs::path{INKCAST_TEST_DATA_DIR} / "claude" / name);
}

interpret::InterpretInput sample_input() {
  protocol::Board board;
  board.revision = 3;
  board.objects.push_back(protocol::ShapeObject{.id = {"obj-2"}, .kind = protocol::ShapeKind::ellipse,
                                                .box = {10, 20, 100, 50}, .text = "DB", .region_ids = {{"1"}}, .rotation = 0});
  return {.marked_jpeg = {0xFF, 0xD8, 0xFF, 0xE0}, .regions = {{.number = 4, .box = {120, 80, 300, 140}, .pixel_count = 900, .ink = {}, .inside_of = {}}},
          .new_ink = {}, .board = board};
}

const interpret::AnthropicApi api{"sk-test", "claude-haiku-5-5"};

Json request_body() { return Json::parse(api.request(sample_input()).body); }

/** The schema's alternative whose `type` is `tag`. */
Json schema_for(const Json& schema, const std::string& tag) {
  for (const auto& alternative : schema["properties"]["actions"]["items"]["anyOf"]) {
    if (alternative["properties"]["type"]["enum"] == Json::array({tag})) {
      return alternative;
    }
  }
  FAIL("no schema for " << tag);
  return schema;
}

std::string error_of(std::string_view body) {
  try {
    (void)api.parse_response(body);
  } catch (const interpret::InterpretError& error) {
    return error.what();
  }
  return {};
}

}  // namespace

TEST_CASE("the request goes to /v1/messages with the key and the API version") {
  const auto request = api.request(sample_input());
  CHECK(request.path == "/v1/messages");
  CHECK(request.headers == interpret::Headers{{"x-api-key", "sk-test"}, {"anthropic-version", "2026-10-21"}});
}

TEST_CASE("the request carries the model, the image, the regions, the board and the schema") {
  const auto body = request_body();
  CHECK(body["model"].get<std::string>() == "claude-haiku-5-5");
  CHECK(body["max_tokens"].get<int>() > 1000);
  CHECK(body["system"].get<std::string>().find("region number") != std::string::npos);

  REQUIRE(body["messages"].size() == 1);
  const auto& message = body["messages"][0];
  CHECK(message["role"].get<std::string>() == "user");
  REQUIRE(message["content"].size() == 2);
  const auto& image = message["content"][0];
  CHECK(image["type"].get<std::string>() == "image");
  CHECK(image["source"]["type"].get<std::string>() == "base64");
  CHECK(image["source"]["media_type"].get<std::string>() == "image/jpeg");
  CHECK(image["source"]["data"].get<std::string>() == "/9j/4A==");
  const auto& text = message["content"][1]["text"].get_ref<const std::string&>();
  CHECK(text.find("region 4: 120, 80, 300, 140") != std::string::npos);
  CHECK(text.find("\"obj-2\"") != std::string::npos);

  CHECK(body["output_config"]["effort"].get<std::string>() == "low");
  CHECK(body["output_config"]["format"]["type"].get<std::string>() == "json_schema");
  CHECK(body["output_config"]["format"]["schema"]["required"] == Json::array({"actions"}));

  for (const auto* forbidden : {"temperature", "top_p", "top_k", "thinking"}) {
    CHECK_FALSE(body.contains(forbidden));
  }
}

TEST_CASE("a region inside a shape on the board says so, so a label isn't taken for a new shape") {
  auto input = sample_input();
  input.regions.push_back({.number = 5, .box = {30, 30, 40, 20}, .pixel_count = 200, .ink = {}, .inside_of = {}});
  input.board.objects.push_back(protocol::ShapeObject{.id = {"obj-9"}, .kind = protocol::ShapeKind::rectangle,
                                                      .box = {0, 0, 500, 500}, .text = std::nullopt, .region_ids = {{"2"}}, .rotation = 0});
  const auto text = interpret::describe_frame(input);
  CHECK(text.find("region 4: 120, 80, 300, 140, inside existing rectangle obj-9 (which has no text yet)\n") !=
        std::string::npos);
  // The innermost shape is named: obj-2 (an ellipse at 10, 20, 100, 50) holds region 5 too.
  CHECK(text.find("region 5: 30, 30, 40, 20, inside existing ellipse obj-2\n") != std::string::npos);
}

TEST_CASE("a region inside a shape of this frame or an earlier one says which") {
  auto input = sample_input();
  input.regions.push_back({.number = 5, .box = {130, 90, 40, 20}, .pixel_count = 200, .ink = {}, .inside_of = 4});
  input.regions.push_back({.number = 6, .box = {600, 600, 40, 20}, .pixel_count = 200, .ink = {}, .inside_of = 2});
  const auto text = interpret::describe_frame(input);
  CHECK(text.find("region 5: 130, 90, 40, 20, inside region 4\n") != std::string::npos);
  CHECK(text.find("region 6: 600, 600, 40, 20, inside region 2 from an earlier frame\n") != std::string::npos);
}

TEST_CASE("the effort is low unless another is given") {
  const interpret::AnthropicApi thorough{"sk-test", "claude-haiku-5-5", "high"};
  CHECK(Json::parse(thorough.request(sample_input()).body)["output_config"]["effort"] == "high");
}

TEST_CASE("the schema has the protocol's fields for every action") {
  const auto body = request_body();
  const auto& schema = body["output_config"]["format"]["schema"];
  CHECK_FALSE(schema["additionalProperties"].get<bool>());
  CHECK(schema["properties"]["actions"]["items"]["anyOf"].size() == std::variant_size_v<protocol::AiAction>);

  for (const auto& entry : fs::directory_iterator(fs::path{INKCAST_PROTOCOL_EXAMPLES_DIR} / "ai-action")) {
    INFO(entry.path().filename().string());
    const auto example = Json::parse(read_file(entry.path()));
    const auto alternative = schema_for(schema, example["type"].get<std::string>());
    CHECK_FALSE(alternative["additionalProperties"].get<bool>());
    std::set<std::string> example_fields;
    for (const auto& [name, value] : example.items()) {
      example_fields.insert(name);
    }
    CHECK(alternative["required"].get<std::set<std::string>>() == example_fields);
  }

  // Every kind the schema allows is one the protocol parser accepts.
  for (const auto* tag : {"shape", "connection"}) {
    const auto alternative = schema_for(schema, tag);
    for (const auto& kind : alternative["properties"]["kind"]["enum"]) {
      Json action = {{"type", tag}, {"regionIds", Json::array({"1"})}, {"kind", kind}, {"text", nullptr}, {"from", nullptr}, {"to", nullptr}};
      if (std::string(tag) == "shape") {
        action.erase("from");
        action.erase("to");
      } else {
        action.erase("text");
      }
      CHECK(std::holds_alternative<protocol::AiAction>(protocol::parse<protocol::AiAction>(action.dump())));
    }
  }
}

TEST_CASE("an answer's text block is parsed into actions, after the thinking block") {
  const auto actions = api.parse_response(recorded("answer.json"));
  REQUIRE(actions.size() == 3);
  const auto& shape = std::get<protocol::ShapeAction>(actions[0]);
  CHECK(shape.region_ids.at(0).value == "4");
  CHECK(shape.text == "API Gateway");
  const auto& connection = std::get<protocol::ConnectionAction>(actions[1]);
  CHECK(std::get<protocol::ObjectEnd>(*connection.to).object_id.value == "obj-2");
  CHECK(std::holds_alternative<protocol::UncertainInkAction>(actions[2]));
}

TEST_CASE("a refusal, a cut-off answer and an answer that is not an actions list are errors") {
  CHECK(error_of(recorded("refusal.json")).find("declined") != std::string::npos);
  CHECK(error_of(recorded("refusal.json")).find("safety classifier") != std::string::npos);
  CHECK(error_of(recorded("max-tokens.json")).find("max_tokens") != std::string::npos);
  CHECK_FALSE(error_of("not json").empty());
  CHECK_FALSE(error_of(R"({"stop_reason":"end_turn","content":[{"type":"text","text":"[]"}]})").empty());
}

TEST_CASE("an action off the protocol shows its regions as drawn, and the rest of the answer stands") {
  const auto off_schema = api.parse_response(recorded("off-schema.json"));
  REQUIRE(off_schema.size() == 1);
  CHECK(std::get<protocol::UncertainInkAction>(off_schema[0]).region_ids.at(0).value == "4");

  const auto mixed = interpret::parse_answer(
      R"({"actions":[{"type":"text","regionIds":["11"],"text":""},{"type":"text","regionIds":["1"],"text":"NOTES"},{"type":"blob"}]})",
      "Model");
  REQUIRE(mixed.size() == 2);
  CHECK(std::get<protocol::UncertainInkAction>(mixed[0]).region_ids.at(0).value == "11");
  CHECK(std::get<protocol::TextAction>(mixed[1]).text == "NOTES");
}

TEST_CASE("an error response names the status and the API's message") {
  const auto message = api.error_message(529, recorded("error.json"));
  CHECK(message.find("529") != std::string::npos);
  CHECK(message.find("overloaded_error: Overloaded") != std::string::npos);
  CHECK(api.error_message(502, "<html>Bad gateway</html>").find("Bad gateway") != std::string::npos);
}
