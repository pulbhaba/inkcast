#include <variant>
#include <vector>

#include <doctest/doctest.h>

#include "fixtures.hpp"
#include "ink/ink_extractor.hpp"
#include "ink/region_diff.hpp"

namespace {

using namespace inkcast::ink;
using inkcast::test::contains;
using inkcast::test::load_fixture;

InkMask ink_of(std::string_view fixture) { return InkExtractor{}.extract(load_fixture(fixture)); }

}  // namespace

TEST_CASE("a clean page seen again is no change") {
  const auto change = RegionDiff{}.new_regions(ink_of("01-clean.jpg"), ink_of("02-clean-again.jpg"), {});
  CHECK(std::holds_alternative<NoChange>(change));
}

TEST_CASE("a drawn rectangle is one new region, and a label in it a new region inside it") {
  const auto clean = ink_of("02-clean-again.jpg");
  const auto rectangle = ink_of("03-rectangle.jpg");
  const auto first = RegionDiff{}.new_regions(clean, rectangle, {});
  REQUIRE(std::holds_alternative<NewRegions>(first));
  const auto known = std::get<NewRegions>(first).regions;
  REQUIRE(known.size() == 1);
  CHECK(known[0].number == 1);
  CHECK(contains(inkcast::test::drawn_rectangle, known[0].box));
  CHECK(contains(known[0].box, {310, 530, 510, 360}));

  const auto second = RegionDiff{}.new_regions(rectangle, ink_of("04-label.jpg"), known);
  REQUIRE(std::holds_alternative<NewRegions>(second));
  const auto& label = std::get<NewRegions>(second).regions;
  REQUIRE(label.size() == 1);
  CHECK(label[0].number == 2);
  CHECK(contains(known[0].box, label[0].box));
}

TEST_CASE("a hand over the page and a lighting change are skipped, not read as ink") {
  const auto accepted = ink_of("04-label.jpg");
  const auto hand = RegionDiff{}.new_regions(accepted, ink_of("05-hand.jpg"), {});
  REQUIRE(std::holds_alternative<PageDisturbed>(hand));
  CHECK(std::get<PageDisturbed>(hand).cause == Disturbance::occlusion);
  const auto lighting = RegionDiff{}.new_regions(accepted, ink_of("06-lighting.jpg"), {});
  REQUIRE(std::holds_alternative<PageDisturbed>(lighting));
  CHECK(std::get<PageDisturbed>(lighting).cause == Disturbance::lighting);
}

namespace {

/** Inks the rectangle from (x, y), `width` by `height`, into `mask`. */
void ink(inkcast::image::Mask& mask, int x, int y, int width, int height) {
  for (int row = y; row < y + height; ++row) {
    for (int column = x; column < x + width; ++column) {
      mask.bits[inkcast::image::pixel_index(column, row, mask.width)] = 1;
    }
  }
}

/** The outline of a box, 3 px thick. */
void outline(inkcast::image::Mask& mask, int x, int y, int width, int height) {
  ink(mask, x, y, width, 3);
  ink(mask, x, y + height - 3, width, 3);
  ink(mask, x, y, 3, height);
  ink(mask, x + width - 3, y, 3, height);
}

}  // namespace

TEST_CASE("a whole diagram at once is a region per shape, arrow and word, and ink at the page's edge is dropped") {
  constexpr int width = 600;
  constexpr int height = 800;
  InkMask page{{width, height, inkcast::image::Bytes(width * height, 0)},
               {.cell_size = 50, .columns = 12, .rows = 16, .brightness = std::vector<std::uint8_t>(12 * 16, 200)}};
  outline(page.ink, 60, 100, 200, 180);   // a box...
  ink(page.ink, 268, 189, 74, 3);         // ...an arrow starting just clear of it...
  outline(page.ink, 350, 100, 200, 180);  // ...and the box it points to
  for (int letter = 0; letter < 3; ++letter) {
    outline(page.ink, 100 + letter * 30, 400, 20, 30);  // a three-letter word
  }
  ink(page.ink, width - 12, 0, 12, height);  // the table past the page's right edge
  ink(page.ink, 0, height - 8, width, 8);    // and a shadow along its bottom

  const auto change = RegionDiff{}.new_regions(without_ink(page), page, {});
  REQUIRE(std::holds_alternative<NewRegions>(change));
  const auto& regions = std::get<NewRegions>(change).regions;
  REQUIRE(regions.size() == 4);
  CHECK(contains({59, 99, 202, 182}, regions[0].box));
  CHECK(contains({349, 99, 202, 182}, regions[1].box));  // numbered top to bottom, then left to right
  CHECK(contains({267, 188, 76, 5}, regions[2].box));
  CHECK(contains({99, 399, 82, 32}, regions[3].box));
}
