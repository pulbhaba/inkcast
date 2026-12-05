#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <algorithm>
#include <optional>
#include <variant>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "fixtures.hpp"
#include "ink/ink_extractor.hpp"
#include "ink/region_diff.hpp"
#include "interpret/local_interpreter.hpp"
#include "interpret/shape_model.hpp"

namespace {

using namespace inkcast;
using interpret::LocalInterpreter;
using interpret::ShapeGuess;
using interpret::ShapeModel;

struct Pgm {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> pixels;
};

/** A binary PGM (P5): white ink on black, as the shape-recognition tools write them. */
Pgm read_pgm(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  REQUIRE_MESSAGE(stream, path.string());
  std::string magic;
  int max = 0;
  Pgm pgm;
  stream >> magic >> pgm.width >> pgm.height >> max;
  stream.get();
  REQUIRE(magic == "P5");
  pgm.pixels.resize(static_cast<std::size_t>(pgm.width) * static_cast<std::size_t>(pgm.height));
  stream.read(reinterpret_cast<char*>(pgm.pixels.data()), static_cast<std::streamsize>(pgm.pixels.size()));
  REQUIRE(stream);
  return pgm;
}

const std::filesystem::path data_dir = std::filesystem::path{INKCAST_TEST_DATA_DIR} / "shape_model";

}  // namespace

// The masks come from shape-recognition (generated drawings of every class, and four real ones from
// Inkcast's own ink masks); expected.txt holds the Python model's answer and probability for each,
// from the same checkpoint the embedded weights were exported from. The C++ framing is meant to be
// bit-exact with common.to_frame, so the probabilities agree to float rounding.
TEST_CASE("the embedded shape model gives the Python model's answers on fixed masks") {
  std::ifstream expected(data_dir / "expected.txt");
  REQUIRE(expected);
  const auto& model = ShapeModel::instance();
  std::string line;
  int checked = 0;
  while (std::getline(expected, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    std::istringstream fields(line);
    std::string name;
    std::string label;
    double probability = 0;
    fields >> name >> label >> probability;
    const auto pgm = read_pgm(data_dir / (name + ".pgm"));
    const auto guess = model.classify(pgm.width, pgm.height, pgm.pixels);
    INFO(name);
    REQUIRE(guess.has_value());
    CHECK(guess->probability == doctest::Approx(probability).epsilon(1e-3));
    const bool writing = label == "writing";
    CHECK(guess->writing == writing);
    if (!writing) {
      const std::string want = label == "curved-connector" ? "curve" : label == "elbow-connector" ? "elbow" : label;
      CHECK(std::string(sketch::name(guess->kind)) == want);
    }
    ++checked;
  }
  CHECK(checked == 16);
}

TEST_CASE("a mask with no ink has no class") {
  const std::vector<std::uint8_t> blank(40 * 30, 0);
  CHECK_FALSE(ShapeModel::instance().classify(40, 30, blank).has_value());
  CHECK_FALSE(ShapeModel::instance().classify(0, 0, {}).has_value());
}

TEST_CASE("the model and sketch are combined as the rule says") {
  using Decision = LocalInterpreter::Decision;
  const auto rec = [](sketch::Kind kind) {
    sketch::Recognition read;
    read.kind = kind;
    return read;
  };
  const auto sure = [](sketch::Kind kind, bool writing = false) {
    return std::optional<ShapeGuess>(ShapeGuess{.kind = kind, .writing = writing, .probability = 0.9F});
  };
  const auto unsure = std::optional<ShapeGuess>(ShapeGuess{.kind = sketch::Kind::star, .writing = false, .probability = 0.59F});

  SUBCASE("no guess, or under the threshold, leaves sketch's reading") {
    CHECK(LocalInterpreter::combine(rec(sketch::Kind::ellipse), std::nullopt).decision == Decision::sketch_only);
    const auto reading = LocalInterpreter::combine(rec(sketch::Kind::ellipse), unsure);
    CHECK(reading.decision == Decision::sketch_only);
    CHECK(reading.recognition.kind == sketch::Kind::ellipse);
    CHECK(LocalInterpreter::combine(rec(sketch::Kind::unknown), unsure).recognition.kind == sketch::Kind::unknown);
  }
  SUBCASE("agreement keeps sketch's geometry") {
    auto read = rec(sketch::Kind::arrow);
    read.head_at_end = true;
    const auto reading = LocalInterpreter::combine(read, sure(sketch::Kind::arrow));
    CHECK(reading.decision == Decision::agree);
    CHECK(reading.recognition.head_at_end);
  }
  SUBCASE("a closed shape sketch missed is supplied by the model") {
    const auto reading = LocalInterpreter::combine(rec(sketch::Kind::unknown), sure(sketch::Kind::hexagon));
    CHECK(reading.decision == Decision::model_supplies);
    CHECK(reading.recognition.kind == sketch::Kind::hexagon);
  }
  SUBCASE("a shape sketch missed needs the model to be sure, not just over the threshold") {
    const auto reading = LocalInterpreter::combine(
        rec(sketch::Kind::unknown), ShapeGuess{.kind = sketch::Kind::hexagon, .writing = false, .probability = 0.7F});
    CHECK(reading.decision == Decision::sketch_only);
    CHECK(reading.recognition.kind == sketch::Kind::unknown);
  }
  SUBCASE("an open stroke sketch missed stays ink: there are no ends to join") {
    const auto reading = LocalInterpreter::combine(rec(sketch::Kind::unknown), sure(sketch::Kind::arrow));
    CHECK(reading.recognition.kind == sketch::Kind::unknown);
  }
  SUBCASE("writing, or a different kind, overrules sketch") {
    CHECK(LocalInterpreter::combine(rec(sketch::Kind::ellipse), sure(sketch::Kind::unknown, true)).recognition.kind ==
          sketch::Kind::unknown);
    const auto reading = LocalInterpreter::combine(rec(sketch::Kind::rectangle), sure(sketch::Kind::ellipse));
    CHECK(reading.decision == Decision::model_vetoes);
    CHECK(reading.recognition.kind == sketch::Kind::unknown);
    CHECK(reading.sketch_kind == sketch::Kind::rectangle);
  }
}

namespace {

using ink::Region;

image::PixelBox box_of(const nlohmann::json& box) {
  return {box[0].get<int>(), box[1].get<int>(), box[2].get<int>(), box[3].get<int>()};
}

double iou(const image::PixelBox& a, const image::PixelBox& b) {
  const double overlap = std::max(0, std::min(a.right(), b.right()) - std::max(a.x, b.x)) *
                         static_cast<double>(std::max(0, std::min(a.bottom(), b.bottom()) - std::max(a.y, b.y)));
  const double both = static_cast<double>(a.width) * a.height + static_cast<double>(b.width) * b.height - overlap;
  return overlap > 0 ? overlap / both : 0;
}

std::string_view shape_name(protocol::ShapeKind kind) {
  using protocol::ShapeKind;
  switch (kind) {
    case ShapeKind::rectangle: return "rectangle";
    case ShapeKind::ellipse: return "ellipse";
    case ShapeKind::diamond: return "diamond";
    case ShapeKind::triangle: return "triangle";
    case ShapeKind::pentagon: return "pentagon";
    case ShapeKind::hexagon: return "hexagon";
    case ShapeKind::star: return "star";
  }
  return {};
}

/** What the local reader made of a region, as the label names of protocol/drawings.md; "ink" for as drawn. */
std::string outcome_of(const std::vector<protocol::AiAction>& actions, int region) {
  const protocol::RegionId id{std::to_string(region)};
  for (const auto& action : actions) {
    if (const auto* shape = std::get_if<protocol::ShapeAction>(&action);
        shape != nullptr && !shape->region_ids.empty() && shape->region_ids.front().value == id.value) {
      return std::string(shape_name(shape->kind));
    }
    if (const auto* connection = std::get_if<protocol::ConnectionAction>(&action);
        connection != nullptr && !connection->region_ids.empty() && connection->region_ids.front().value == id.value) {
      return connection->kind == protocol::ConnectionKind::arrow ? "arrow" : "line";
    }
  }
  return "ink";
}

struct Score {
  int drawings = 0;
  int right = 0;
  /** Shown as a different shape or connection than drawn. */
  int wrong = 0;
};

/** Reads every drawing a person expects on the page, with `sketch` alone or with the model too. */
Score score_page(const nlohmann::json& page, bool model) {
  const ink::InkExtractor extractor;
  const ink::RegionDiff diff;
  const auto after = extractor.extract(test::load_fixture("real/" + page.at("photo").get<std::string>()));
  std::vector<Region> known;
  ink::InkMask previous = ink::without_ink(after);
  if (!page.at("before").is_null()) {
    previous = extractor.extract(test::load_fixture("real/" + page.at("before").get<std::string>()));
    const auto first = diff.new_regions(ink::without_ink(previous), previous, {});
    REQUIRE(std::holds_alternative<ink::NewRegions>(first));
    known = std::get<ink::NewRegions>(first).regions;
  }
  const auto change = diff.new_regions(previous, after, known);
  REQUIRE(std::holds_alternative<ink::NewRegions>(change));
  const auto& found = std::get<ink::NewRegions>(change);

  interpret::LocalInterpreter reader;
  reader.use_shape_model = model;
  interpret::InterpretInput input;
  input.regions = found.regions;
  input.new_ink = found.new_ink;
  const auto actions = reader.interpret(input);

  Score score;
  std::vector<bool> taken(found.regions.size(), false);
  for (const auto& drawing : page.at("drawings")) {
    ++score.drawings;
    // The free region overlapping the drawing best, at least half.
    std::optional<std::size_t> best;
    double best_overlap = 0.5;
    for (std::size_t r = 0; r < found.regions.size(); ++r) {
      const double overlap = iou(box_of(drawing.at("box")), found.regions[r].box);
      if (!taken[r] && overlap >= best_overlap) {
        best = r;
        best_overlap = overlap;
      }
    }
    if (!best) {
      continue;
    }
    taken[*best] = true;
    const auto want = drawing.at("kind").get<std::string>();
    const auto got = outcome_of(actions, found.regions[*best].number);
    // Writing and other ink is right as drawn.
    const bool right = got == (want == "writing" ? "ink" : want);
    score.right += right ? 1 : 0;
    score.wrong += !right && got != "ink" ? 1 : 0;
    const std::string reader_name = model ? " [model] " : " [sketch] ";
    MESSAGE(page.at("photo").get<std::string>(), reader_name, drawing.at("name").get<std::string>(), ": expected ", want,
            ", read as ", got);
  }
  return score;
}

}  // namespace

// The A/B on real photos: the model must never make the local reader worse than `sketch` alone.
TEST_CASE("the shape model reads the real fixture drawings at least as well as sketch alone") {
  std::ifstream stream(std::filesystem::path{INKCAST_FIXTURES_DIR} / "real" / "expected.json");
  REQUIRE(stream);
  const auto expected = nlohmann::json::parse(stream);
  Score sketch_total;
  Score model_total;
  for (const auto& page : expected.at("pages")) {
    const auto before = score_page(page, false);
    const auto after = score_page(page, true);
    INFO(page.at("photo").get<std::string>());
    CHECK(after.right >= before.right);
    CHECK(after.wrong <= before.wrong);
    sketch_total.drawings += before.drawings;
    sketch_total.right += before.right;
    sketch_total.wrong += before.wrong;
    model_total.right += after.right;
    model_total.wrong += after.wrong;
    MESSAGE(page.at("photo").get<std::string>(), ": sketch ", before.right, " right, ", before.wrong, " wrong; with the model ",
            after.right, " right, ", after.wrong, " wrong, of ", before.drawings);
  }
  MESSAGE("all pages: sketch ", sketch_total.right, " right, ", sketch_total.wrong, " wrong; with the model ",
          model_total.right, " right, ", model_total.wrong, " wrong, of ", sketch_total.drawings);
}
