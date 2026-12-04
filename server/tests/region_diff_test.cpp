#include <algorithm>
#include <cstdlib>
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
  CHECK(label[0].inside_of == 1);  // the rectangle drawn in the frame before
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

namespace {

/** Inks a straight stroke from (x0, y0) to (x1, y1), 3 px thick. */
void stroke(inkcast::image::Mask& mask, int x0, int y0, int x1, int y1) {
  const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
  for (int s = 0; s <= steps; ++s) {
    const int x = x0 + (x1 - x0) * s / steps;
    const int y = y0 + (y1 - y0) * s / steps;
    ink(mask, x - 1, y - 1, 3, 3);
  }
}

}  // namespace

TEST_CASE("a shape is split from the arrows touching it, and what's inside it is a region inside it") {
  constexpr int width = 600;
  constexpr int height = 800;
  InkMask page{{width, height, inkcast::image::Bytes(width * height, 0)},
               {.cell_size = 50, .columns = 12, .rows = 16, .brightness = std::vector<std::uint8_t>(12 * 16, 200)}};
  outline(page.ink, 60, 100, 200, 180);  // a box...
  stroke(page.ink, 258, 190, 420, 190);  // ...an arrow leaving it...
  stroke(page.ink, 420, 190, 405, 178);
  stroke(page.ink, 420, 190, 405, 202);
  stroke(page.ink, 160, 420, 160, 282);  // ...an arrow drawn up to it, its tip on the outline...
  stroke(page.ink, 160, 282, 150, 297);
  stroke(page.ink, 160, 282, 170, 297);
  outline(page.ink, 120, 150, 40, 50);   // ...a ring with a digit in it, inside the box...
  ink(page.ink, 139, 165, 3, 20);
  stroke(page.ink, 50, 600, 250, 600);   // ...and a long line broken by a small gap
  stroke(page.ink, 262, 600, 450, 600);

  const auto change = RegionDiff{}.new_regions(without_ink(page), page, {});
  REQUIRE(std::holds_alternative<NewRegions>(change));
  const auto& found = std::get<NewRegions>(change);
  const auto& regions = found.regions;
  REQUIRE(regions.size() == 5);
  CHECK(contains({55, 95, 212, 192}, regions[0].box));  // the box, with the stubs of arrows touching it
  CHECK(regions[1].box.x >= 119);                       // the ring with its digit, inside the box
  CHECK(contains({119, 149, 42, 52}, regions[1].box));
  CHECK(regions[1].inside_of == regions[0].number);
  CHECK(regions[2].box.x >= 255);                       // the arrow leaving the box, head and all
  CHECK(contains({255, 175, 168, 30}, regions[2].box));
  CHECK(regions[2].box.right() >= 420);
  CHECK(regions[3].box.y >= 270);                       // the arrow drawn up to it keeps its head
  CHECK(contains({147, 270, 26, 152}, regions[3].box));
  CHECK(regions[3].box.y <= 284);
  CHECK(regions[4].box.x <= 50);                        // the broken line is one region
  CHECK(regions[4].box.right() >= 450);
  CHECK_FALSE(regions[0].inside_of.has_value());
  CHECK_FALSE(regions[2].inside_of.has_value());

  // Every new ink pixel is in exactly one region's ink.
  int total = 0;
  inkcast::image::Bytes seen(found.new_ink.bits.size(), 0);
  for (const auto& region : regions) {
    REQUIRE(region.ink.width == region.box.width);
    REQUIRE(region.ink.height == region.box.height);
    int count = 0;
    for (int y = 0; y < region.box.height; ++y) {
      for (int x = 0; x < region.box.width; ++x) {
        if (region.ink.bits[inkcast::image::pixel_index(x, y, region.box.width)] != 0) {
          auto& pixel = seen[inkcast::image::pixel_index(region.box.x + x, region.box.y + y, width)];
          CHECK(pixel == 0);
          pixel = 1;
          ++count;
        }
      }
    }
    CHECK(count == region.pixel_count);
    total += count;
  }
  CHECK(total == found.new_ink_pixels);
}
