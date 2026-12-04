#include <variant>
#include <vector>

#include <doctest/doctest.h>

#include "fixtures.hpp"
#include "ink/marked_image.hpp"

TEST_CASE("the marked image is a 1200 px JPEG with the region boxes drawn on it") {
  const std::vector<inkcast::ink::Region> regions{{1, {290, 510, 550, 400}, 9000, {}, {}}, {2, {430, 648, 230, 126}, 3400, {}, {}}};
  const auto jpeg = inkcast::ink::MarkedImage{}.render(inkcast::test::load_fixture("04-label.jpg"), regions);
  const auto decoded = inkcast::image::decode_jpeg(jpeg);
  REQUIRE(std::holds_alternative<inkcast::image::RgbImage>(decoded));
  const auto& marked = std::get<inkcast::image::RgbImage>(decoded);
  CHECK(marked.width == 848);
  CHECK(marked.height == 1200);
  // The middle of region 1's left edge in the 0.75-scale copy: 4 px of padding, then 3 px of outline.
  const auto red = inkcast::image::pixel_index(290 * 3 / 4 - 6, 500, marked.width) * 3;
  CHECK(marked.pixels[red] > 180);
  CHECK(marked.pixels[red + 1] < 120);
}
