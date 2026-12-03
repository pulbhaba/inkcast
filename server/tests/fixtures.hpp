#pragma once

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <variant>

#include <doctest/doctest.h>

#include "image/codec.hpp"

namespace inkcast::test {

/** The JPEG of one of the generated pages in fixtures/ (see tools/make_fixtures.cpp), as the phone would send it. */
inline image::Bytes fixture_jpeg(std::string_view name) {
  std::ifstream stream(std::filesystem::path{INKCAST_FIXTURES_DIR} / name, std::ios::binary);
  image::Bytes jpeg{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
  REQUIRE_MESSAGE(!jpeg.empty(), std::string(name));
  return jpeg;
}

/** Reads and decodes one of the generated pages in fixtures/. */
inline image::RgbImage load_fixture(std::string_view name) {
  const auto path = std::filesystem::path{INKCAST_FIXTURES_DIR} / name;
  const image::Bytes jpeg = fixture_jpeg(name);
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
