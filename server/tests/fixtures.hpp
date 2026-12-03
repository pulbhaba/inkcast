#pragma once

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <variant>

#include <doctest/doctest.h>

#include "image/codec.hpp"

namespace inkcast::test {

/** Reads and decodes one of the generated pages in fixtures/ (see tools/make_fixtures.cpp). */
inline image::RgbImage load_fixture(std::string_view name) {
  const auto path = std::filesystem::path{INKCAST_FIXTURES_DIR} / name;
  std::ifstream stream(path, std::ios::binary);
  const image::Bytes jpeg{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
  auto decoded = image::decode_jpeg(jpeg);
  REQUIRE_MESSAGE(std::holds_alternative<image::RgbImage>(decoded), path.string());
  return std::get<image::RgbImage>(std::move(decoded));
}

/** Where make-fixtures draws the rectangle, give or take its overshoot and the frame jitter. */
inline constexpr image::PixelBox drawn_rectangle{280, 500, 570, 420};

inline bool contains(const image::PixelBox& outer, const image::PixelBox& inner) {
  return inner.x >= outer.x && inner.y >= outer.y && inner.right() <= outer.right() && inner.bottom() <= outer.bottom();
}

}  // namespace inkcast::test
