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
