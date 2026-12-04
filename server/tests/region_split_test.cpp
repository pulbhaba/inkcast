#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "fixtures.hpp"
#include "ink/ink_extractor.hpp"
#include "ink/region_diff.hpp"

namespace {

using namespace inkcast;

image::PixelBox box_of(const nlohmann::json& box) {
  return {box[0].get<int>(), box[1].get<int>(), box[2].get<int>(), box[3].get<int>()};
}

double iou(const image::PixelBox& a, const image::PixelBox& b) {
  const double overlap = std::max(0, std::min(a.right(), b.right()) - std::max(a.x, b.x)) *
                         static_cast<double>(std::max(0, std::min(a.bottom(), b.bottom()) - std::max(a.y, b.y)));
  const double both = static_cast<double>(a.width) * a.height + static_cast<double>(b.width) * b.height - overlap;
  return overlap > 0 ? overlap / both : 0;
}

struct Counts {
  int drawings = 0;
  int matched = 0;
  int links = 0;
  int links_right = 0;
  int extra = 0;
};

/** The new regions of one page: run as the server would, after its `before` page when it has one. */
std::pair<std::vector<ink::Region>, std::vector<ink::Region>> regions_of(const nlohmann::json& page) {
  const ink::InkExtractor extractor;
  const ink::RegionDiff diff;
  const auto after = extractor.extract(test::load_fixture("real/" + page.at("photo").get<std::string>()));
  if (page.at("before").is_null()) {
    const auto change = diff.new_regions(ink::without_ink(after), after, {});
    REQUIRE(std::holds_alternative<ink::NewRegions>(change));
    return {{}, std::get<ink::NewRegions>(change).regions};
  }
  const auto before = extractor.extract(test::load_fixture("real/" + page.at("before").get<std::string>()));
  const auto first = diff.new_regions(ink::without_ink(before), before, {});
  REQUIRE(std::holds_alternative<ink::NewRegions>(first));
  auto known = std::get<ink::NewRegions>(first).regions;
  const auto second = diff.new_regions(before, after, known);
  REQUIRE(std::holds_alternative<ink::NewRegions>(second));
  return {std::move(known), std::get<ink::NewRegions>(second).regions};
}

/** Matches regions to the page's expected drawings and counts what's right. */
Counts count_page(const nlohmann::json& page) {
  const auto photo = page.at("photo").get<std::string>();
  const auto [known, regions] = regions_of(page);
  const auto& drawings = page.at("drawings");
  // Each drawing takes the free region overlapping it best; each region matches at most one drawing.
  std::vector<std::optional<std::size_t>> match(drawings.size());
  std::vector<bool> taken(regions.size(), false);
  struct Pair {
    double overlap;
    std::size_t drawing;
    std::size_t region;
  };
  std::vector<Pair> pairs;
  for (std::size_t d = 0; d < drawings.size(); ++d) {
    for (std::size_t r = 0; r < regions.size(); ++r) {
      const double overlap = iou(box_of(drawings[d].at("box")), regions[r].box);
      if (overlap >= 0.5) {
        pairs.push_back({overlap, d, r});
      }
    }
  }
  std::ranges::sort(pairs, [](const Pair& a, const Pair& b) { return a.overlap > b.overlap; });
  for (const auto& pair : pairs) {
    if (!match[pair.drawing] && !taken[pair.region]) {
      match[pair.drawing] = pair.region;
      taken[pair.region] = true;
    }
  }
  Counts counts;
  counts.drawings = static_cast<int>(drawings.size());
  for (std::size_t d = 0; d < drawings.size(); ++d) {
    const auto& drawing = drawings[d];
    const auto name = drawing.at("name").get<std::string>();
    const bool linked = drawing.contains("insideOf") || drawing.contains("insideOfBox");
    counts.links += linked ? 1 : 0;
    if (!match[d]) {
      MESSAGE(photo, ": no region for ", name);
      continue;
    }
    ++counts.matched;
    const auto& region = regions[*match[d]];
    std::optional<int> want;
    if (drawing.contains("insideOf")) {
      const auto& outer = match[drawing.at("insideOf").get<std::size_t>()];
      want = outer ? std::optional<int>(regions[*outer].number) : std::nullopt;
    } else if (drawing.contains("insideOfBox")) {
      const auto outer_box = box_of(drawing.at("insideOfBox"));
      const auto best = std::ranges::max_element(known, [&](const ink::Region& a, const ink::Region& b) {
        return iou(a.box, outer_box) < iou(b.box, outer_box);
      });
      if (best != known.end() && iou(best->box, outer_box) >= 0.5) {
        want = best->number;
      }
    }
    if (linked) {
      const bool right = want && region.inside_of == want;
      counts.links_right += right ? 1 : 0;
      if (!right) {
        MESSAGE(photo, ": ", name, " is region ", region.number, ", inside of ",
                region.inside_of ? std::to_string(*region.inside_of) : "nothing", ", expected ",
                want ? std::to_string(*want) : "an unmatched region");
      }
    }
  }
  for (std::size_t r = 0; r < regions.size(); ++r) {
    if (!taken[r]) {
      ++counts.extra;
      const auto& box = regions[r].box;
      MESSAGE(photo, ": extra region ", regions[r].number, " at ", box.x, ", ", box.y, ", ", box.width, ", ",
              box.height);
    }
  }
  MESSAGE(photo, ": drawings ", counts.matched, " of ", counts.drawings, ", inside links ", counts.links_right, " of ",
          counts.links, ", extra regions ", counts.extra);
  return counts;
}

}  // namespace

TEST_CASE("the regions on real pages match the drawings a person expects") {
  // What splitting finds now, as floors (and a ceiling on extra regions), so a change that loses
  // drawings fails. The extras are mostly the printed "NOTES" and specks at the page's edge the ink
  // extractor lets through; the warm iPhone page's ink is too faint and broken for most of its shapes.
  struct Floor {
    std::string photo;
    int matched = 0;
    int links_right = 0;
    int max_extra = 0;
  };
  const std::vector<Floor> floors{
      {"oukitel-page1.jpg", 9, 2, 3}, {"oukitel-page2-after.jpg", 1, 1, 3}, {"oukitel-page3-after.jpg", 4, 2, 1},
      {"oukitel-page4.jpg", 14, 5, 1}, {"iphone-page4.jpg", 14, 5, 2},     {"iphone-page4-warm.jpg", 8, 0, 14},
  };
  std::ifstream stream(std::filesystem::path{INKCAST_FIXTURES_DIR} / "real" / "expected.json");
  REQUIRE(stream);
  const auto expected = nlohmann::json::parse(stream);
  int pages = 0;
  for (const auto& page : expected.at("pages")) {
    const auto photo = page.at("photo").get<std::string>();
    const auto floor = std::ranges::find(floors, photo, &Floor::photo);
    REQUIRE_MESSAGE(floor != floors.end(), photo);
    const auto counts = count_page(page);
    INFO(photo);
    CHECK(counts.matched >= floor->matched);
    CHECK(counts.links_right >= floor->links_right);
    CHECK(counts.extra <= floor->max_extra);
    ++pages;
  }
  CHECK(pages == static_cast<int>(floors.size()));
}
