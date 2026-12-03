#include <algorithm>
#include <cstdlib>

#include <doctest/doctest.h>

#include "fixtures.hpp"
#include "image/components.hpp"
#include "ink/ink_extractor.hpp"

namespace {

using inkcast::ink::InkExtractor;
using inkcast::test::load_fixture;

int ink_pixels(const inkcast::ink::InkMask& mask) {
  return static_cast<int>(std::ranges::count(mask.ink.bits, 1));
}

}  // namespace

TEST_CASE("a clean page has no ink despite its texture and noise") {
  const auto mask = InkExtractor{}.extract(load_fixture("01-clean.jpg"));
  CHECK(ink_pixels(mask) == 0);
}

TEST_CASE("the drawn ink is found the same under a lighting gradient") {
  const auto even = InkExtractor{}.extract(load_fixture("04-label.jpg"));
  const auto shaded = InkExtractor{}.extract(load_fixture("06-lighting.jpg"));
  const auto components = inkcast::image::label_components(shaded.ink).components;
  for (const auto& component : components) {
    CHECK(inkcast::test::contains(inkcast::test::drawn_rectangle, component.box));
  }
  CHECK(ink_pixels(even) > 5000);
  CHECK(std::abs(ink_pixels(shaded) - ink_pixels(even)) < ink_pixels(even) / 10);
}
