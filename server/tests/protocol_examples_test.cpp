#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "protocol/json.hpp"

namespace {

namespace fs = std::filesystem;
namespace protocol = inkcast::protocol;

const fs::path examples_dir{INKCAST_PROTOCOL_EXAMPLES_DIR};

std::vector<fs::path> json_files(const fs::path& dir) {
  std::vector<fs::path> files;
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (entry.path().extension() == ".json") {
      files.push_back(entry.path());
    }
  }
  std::ranges::sort(files);
  return files;
}

std::string read_file(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  std::ostringstream content;
  content << stream.rdbuf();
  return content.str();
}

/** Every example parses and serialises back to the same JSON, there is one per variant, and every invalid one is rejected. */
template <class Message>
void check_examples(std::string_view folder) {
  const auto valid_files = json_files(examples_dir / folder);
  std::set<std::size_t> variants_seen;
  for (const auto& file : valid_files) {
    INFO(file.filename().string());
    const auto text = read_file(file);
    const auto result = protocol::parse<Message>(text);
    const auto* error = std::get_if<protocol::ParseError>(&result);
    REQUIRE_MESSAGE(error == nullptr, (error == nullptr ? "" : error->message));
    const auto& message = std::get<Message>(result);
    variants_seen.insert(message.index());
    CHECK(nlohmann::json::parse(protocol::serialise(message)) == nlohmann::json::parse(text));
  }
  CHECK(variants_seen.size() == std::variant_size_v<Message>);

  const auto invalid_files = json_files(examples_dir / "invalid" / folder);
  CHECK_FALSE(invalid_files.empty());
  for (const auto& file : invalid_files) {
    INFO(file.filename().string());
    CHECK(std::holds_alternative<protocol::ParseError>(protocol::parse<Message>(read_file(file))));
  }
}

}  // namespace

TEST_CASE("phone message examples") { check_examples<protocol::PhoneMessage>("phone-message"); }
TEST_CASE("browser message examples") { check_examples<protocol::BrowserMessage>("browser-message"); }
TEST_CASE("viewer message examples") { check_examples<protocol::ViewerMessage>("viewer-message"); }
TEST_CASE("board op examples") { check_examples<protocol::BoardOp>("board-op"); }
TEST_CASE("AI action examples") { check_examples<protocol::AiAction>("ai-action"); }
