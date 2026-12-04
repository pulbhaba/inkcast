#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <variant>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "fixtures.hpp"
#include "ink/ink_extractor.hpp"
#include "ink/region_diff.hpp"
#include "sketch/sketch.hpp"

namespace {

using namespace inkcast;

struct Box {
  double left = 0;
  double top = 0;
  double right = 0;
  double bottom = 0;
};

double iou(const Box& a, const Box& b) {
  const double overlap = std::max(0.0, std::min(a.right, b.right) - std::max(a.left, b.left)) *
                         std::max(0.0, std::min(a.bottom, b.bottom) - std::max(a.top, b.top));
  const double area_a = (a.right - a.left) * (a.bottom - a.top);
  const double area_b = (b.right - b.left) * (b.bottom - b.top);
  return overlap > 0 ? overlap / (area_a + area_b - overlap) : 0;
}

/** The stroke's box, widened by half the pen on each side so it covers the ink, not just the centre line. */
Box box_of(const sketch::Stroke& stroke, double pen) {
  Box box{stroke.points[0].x, stroke.points[0].y, stroke.points[0].x, stroke.points[0].y};
  for (const auto& point : stroke.points) {
    box.left = std::min(box.left, point.x);
    box.top = std::min(box.top, point.y);
    box.right = std::max(box.right, point.x);
    box.bottom = std::max(box.bottom, point.y);
  }
  return {box.left - pen / 2, box.top - pen / 2, box.right + 1 + pen / 2, box.bottom + 1 + pen / 2};
}

struct Matches {
  int shapes = 0;
  int shapes_found = 0;
  int arrows = 0;
  int arrows_found = 0;
  double trace_ms = 0;
};

/** Traces all of a page's ink and counts the expected closed shapes and arrows some stroke matches. */
Matches match_page(const nlohmann::json& page) {
  const auto photo = page.at("photo").get<std::string>();
  const auto mask = ink::InkExtractor{}.extract(test::load_fixture("real/" + photo));
  const auto change = ink::RegionDiff{}.new_regions(ink::without_ink(mask), mask, {});
  REQUIRE(std::holds_alternative<ink::NewRegions>(change));
  const auto& new_ink = std::get<ink::NewRegions>(change).new_ink;
  const auto started = std::chrono::steady_clock::now();
  const auto tracing = sketch::Tracer{}.trace({.width = new_ink.width, .height = new_ink.height, .bits = new_ink.bits});
  Matches found;
  found.trace_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
  for (const auto& drawing : page.at("drawings")) {
    const auto kind = drawing.at("kind").get<std::string>();
    const auto& b = drawing.at("box");
    const Box expected{b[0].get<double>(), b[1].get<double>(), b[0].get<double>() + b[2].get<double>(),
                       b[1].get<double>() + b[3].get<double>()};
    const bool shape = kind == "ellipse" || kind == "rectangle";
    if (!shape && kind != "arrow") {
      continue;
    }
    const bool matched = std::ranges::any_of(tracing.strokes, [&](const sketch::Stroke& stroke) {
      return stroke.closed == shape && iou(box_of(stroke, tracing.stroke_width), expected) >= (shape ? 0.5 : 0.3);
    });
    (shape ? found.shapes : found.arrows) += 1;
    (shape ? found.shapes_found : found.arrows_found) += matched ? 1 : 0;
    if (!matched) {
      MESSAGE(photo, ": no stroke for ", drawing.at("name").get<std::string>());
    }
  }
  MESSAGE(photo, ": ", tracing.strokes.size(), " strokes, pen ", tracing.stroke_width, " px, closed shapes ",
          found.shapes_found, " of ", found.shapes, ", arrows ", found.arrows_found, " of ", found.arrows,
          ", traced in ", found.trace_ms, " ms");
  return found;
}

}  // namespace

TEST_CASE("the strokes traced on real pages match their circles, boxes and arrows") {
  // What the tracer finds now, as floors, so a change that loses strokes fails. The misses: the
  // first arrow's shaft is too faint for the ink mask near the circle, arrowheads tangle with the
  // circles they touch, and the warm iPhone page's faint ink breaks into pieces.
  struct Floor {
    std::string photo;
    int shapes = 0;
    int arrows = 0;
  };
  const std::vector<Floor> floors{{"oukitel-page1.jpg", 4, 2},
                                  {"oukitel-page4.jpg", 3, 2},
                                  {"iphone-page4.jpg", 3, 2},
                                  {"iphone-page4-warm.jpg", 0, 2}};
  std::ifstream stream(std::filesystem::path{INKCAST_FIXTURES_DIR} / "real" / "expected.json");
  REQUIRE(stream);
  const auto expected = nlohmann::json::parse(stream);
  int pages = 0;
  for (const auto& page : expected.at("pages")) {
    if (!page.at("before").is_null()) {
      continue;
    }
    const auto photo = page.at("photo").get<std::string>();
    const auto floor = std::ranges::find(floors, photo, &Floor::photo);
    REQUIRE_MESSAGE(floor != floors.end(), photo);
    const auto found = match_page(page);
    INFO(photo);
    CHECK(found.shapes_found >= floor->shapes);
    CHECK(found.arrows_found >= floor->arrows);
    ++pages;
  }
  CHECK(pages == static_cast<int>(floors.size()));
}
