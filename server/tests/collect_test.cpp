#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "collect/collector.hpp"
#include "collect/drawing_json.hpp"
#include "collect/drawing_store.hpp"
#include "fixtures.hpp"
#include "interpret/null_interpreter.hpp"
#include "session/frame_pipeline.hpp"
#include "temp_dir.hpp"

namespace {

namespace fs = std::filesystem;
namespace collect = inkcast::collect;
using inkcast::test::TempDir;

const fs::path examples_dir{INKCAST_PROTOCOL_EXAMPLES_DIR};

std::string read_file(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  std::ostringstream content;
  content << stream.rdbuf();
  return content.str();
}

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

/** A PNG's width and height, from its IHDR chunk. */
std::pair<int, int> png_size(const std::string& png) {
  REQUIRE(png.size() > 24);
  const auto at = [&png](std::size_t offset) {
    int value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
      value = (value << 8) | static_cast<std::uint8_t>(png[offset + i]);
    }
    return value;
  };
  return {at(16), at(20)};
}

}  // namespace

TEST_CASE("drawing and label examples are read, and the invalid ones refused") {
  const auto files = json_files(examples_dir / "drawing");
  REQUIRE(files.size() == 2);
  for (const auto& file : files) {
    INFO(file.filename().string());
    const auto text = read_file(file);
    if (nlohmann::json::parse(text)["format"] == "inkcast-drawing") {
      const auto drawing = collect::parse_drawing(text);
      REQUIRE(std::holds_alternative<collect::Drawing>(drawing));
      CHECK(nlohmann::json::parse(collect::serialise(std::get<collect::Drawing>(drawing))) == nlohmann::json::parse(text));
    } else {
      const auto label = collect::parse_label(text);
      REQUIRE(std::holds_alternative<collect::Label>(label));
      CHECK(nlohmann::json::parse(collect::serialise(std::get<collect::Label>(label))) == nlohmann::json::parse(text));
    }
  }
  const auto invalid = json_files(examples_dir / "invalid" / "drawing");
  CHECK_FALSE(invalid.empty());
  for (const auto& file : invalid) {
    INFO(file.filename().string());
    const auto text = read_file(file);
    CHECK(std::holds_alternative<inkcast::protocol::ParseError>(collect::parse_drawing(text)));
    CHECK(std::holds_alternative<inkcast::protocol::ParseError>(collect::parse_label(text)));
  }
}

TEST_CASE("folder and drawing names are checked exactly") {
  CHECK(collect::is_folder_name("20261204-100432"));
  CHECK_FALSE(collect::is_folder_name("20261204-10043"));
  CHECK_FALSE(collect::is_folder_name(".."));
  CHECK_FALSE(collect::is_folder_name("20261204/100432"));
  CHECK(collect::is_drawing_name("0007-r12"));
  CHECK(collect::is_drawing_name("12345-r1"));
  CHECK_FALSE(collect::is_drawing_name("007-r12"));
  CHECK_FALSE(collect::is_drawing_name("0007-r"));
  CHECK_FALSE(collect::is_drawing_name("0007-r1/.."));
  CHECK(collect::drawing_name(7, 12) == "0007-r12");
  CHECK(collect::drawing_name(12345, 3) == "12345-r3");
  CHECK(collect::is_folder_name(collect::folder_name(std::chrono::system_clock::now())));
  CHECK(collect::is_utc_time(collect::utc_time(std::chrono::system_clock::now())));
  CHECK(collect::utc_time(std::chrono::system_clock::time_point{}) == "1970-01-01T00:00:00Z");
}

TEST_CASE("a label must be one of the list, for a well-named drawing, with no other field") {
  const nlohmann::json good{{"format", "inkcast-label"}, {"version", 1}, {"drawing", "20261204-100432/0007-r12"},
                            {"label", "curved-connector"}, {"labelledAt", "2026-12-04T00:20:13Z"}, {"note", "a hook"}};
  CHECK(std::holds_alternative<collect::Label>(collect::parse_label(good.dump())));
  for (const auto& [key, value] : std::vector<std::pair<std::string, nlohmann::json>>{
           {"version", 2}, {"drawing", "../0007-r12"}, {"labelledAt", "2026-12-04 00:20:13"}, {"note", 3}, {"kind", "x"}}) {
    INFO(key);
    auto bad = good;
    bad[key] = value;
    CHECK(std::holds_alternative<inkcast::protocol::ParseError>(collect::parse_label(bad.dump())));
  }
}

TEST_CASE("collecting a real page saves each region's drawing, photo and ink, and nothing else") {
  const TempDir dir;
  const inkcast::session::FramePipeline pipeline;
  inkcast::interpret::NullInterpreter interpreter;
  auto result = pipeline.run(inkcast::test::fixture_jpeg("real/oukitel-page1.jpg"), {}, {}, interpreter, {});
  auto* planned = std::get_if<inkcast::session::Planned>(&result.outcome);
  REQUIRE(planned != nullptr);
  REQUIRE_FALSE(planned->regions.empty());

  const collect::Collector collector(dir.path());
  CHECK(collector.save(7, planned->page, planned->regions) == static_cast<int>(planned->regions.size()));

  const std::set<std::string> fields{"format", "version", "id",       "savedAt", "page", "region",      "box",
                                     "insideOf", "photo", "photoBox", "ink",     "strokeWidth", "strokes"};
  const auto folder = collector.folder().filename().string();
  for (const auto& region : planned->regions) {
    const auto name = collect::drawing_name(7, region.number);
    INFO(name);
    const auto text = read_file(collector.folder() / (name + ".json"));
    const auto parsed = collect::parse_drawing(text);
    REQUIRE(std::holds_alternative<collect::Drawing>(parsed));
    const auto& drawing = std::get<collect::Drawing>(parsed);
    std::set<std::string> keys;
    const auto json = nlohmann::json::parse(text);
    for (const auto& [key, value] : json.items()) {
      keys.insert(key);
    }
    CHECK(keys == fields);
    CHECK(drawing.id == folder + "/" + name);
    CHECK(drawing.region == region.number);
    CHECK(drawing.inside_of == region.inside_of);
    CHECK(drawing.box.x == region.box.x);
    CHECK(drawing.box.width == region.box.width);
    CHECK(drawing.photo_box.x <= drawing.box.x);
    CHECK(drawing.photo_box.right() >= drawing.box.right());
    CHECK(drawing.photo_box.right() <= drawing.page_width);
    CHECK(drawing.stroke_width > 0);
    CHECK_FALSE(drawing.strokes.empty());

    const auto photo = read_file(collector.folder() / drawing.photo);
    const auto decoded = inkcast::image::decode_jpeg(
        std::span(reinterpret_cast<const std::uint8_t*>(photo.data()), photo.size()));
    REQUIRE(std::holds_alternative<inkcast::image::RgbImage>(decoded));
    CHECK(std::get<inkcast::image::RgbImage>(decoded).width == drawing.photo_box.width);
    CHECK(std::get<inkcast::image::RgbImage>(decoded).height == drawing.photo_box.height);
    CHECK(png_size(read_file(collector.folder() / drawing.ink)) == std::pair{drawing.box.width, drawing.box.height});
  }

  const auto listed = collect::DrawingStore(dir.path()).list();
  CHECK(listed.size() == planned->regions.size());
  CHECK(listed.front().id == folder + "/" + collect::drawing_name(7, planned->regions.back().number));
}

TEST_CASE("a collector that can't write logs and carries on") {
  const TempDir dir;
  // A file where the run's folder should go.
  const collect::Collector collector(dir.path() / "not-a-folder");
  std::ofstream(dir.path() / "not-a-folder") << "x";
  inkcast::ink::Region region{.number = 1, .box = {0, 0, 2, 2}, .pixel_count = 1, .ink = {2, 2, {1, 0, 0, 0}}, .inside_of = {}};
  const inkcast::image::RgbImage page{4, 4, inkcast::image::Bytes(48, 255)};
  CHECK(collector.save(1, page, std::span(&region, 1)) == 0);
}
