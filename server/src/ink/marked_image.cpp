#include "ink/marked_image.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "image/codec.hpp"

namespace inkcast::ink {

namespace {

using image::pixel_index;
using image::PixelBox;
using image::RgbImage;

struct Rgb {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
};

constexpr Rgb mark_color{230, 20, 60};
constexpr Rgb label_text_color{255, 255, 255};
constexpr int outline_thickness = 3;
/** Space between the ink and its box, so the box never covers a stroke. */
constexpr int box_padding = 4;
constexpr int font_scale = 3;
constexpr int label_padding = 3;

/** 5x7 bitmap digits; each row's low five bits are its pixels, left to right from bit 4. */
constexpr int glyph_width = 5;
constexpr int glyph_height = 7;
constexpr std::array<std::array<std::uint8_t, glyph_height>, 10> digit_glyphs{{
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E},  // 0
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},  // 1
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F},  // 2
    {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},  // 3
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},  // 4
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},  // 5
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E},  // 6
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},  // 7
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},  // 8
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},  // 9
}};

/** Area-averaging resize: each output pixel is the mean of the input pixels it covers. */
RgbImage resize(const RgbImage& page, int width, int height) {
  RgbImage out{width, height, image::Bytes(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3)};
  const double sx = static_cast<double>(page.width) / width;
  const double sy = static_cast<double>(page.height) / height;
  for (int y = 0; y < height; ++y) {
    const int y0 = static_cast<int>(y * sy);
    const int y1 = std::clamp(static_cast<int>((y + 1) * sy), y0 + 1, page.height);
    for (int x = 0; x < width; ++x) {
      const int x0 = static_cast<int>(x * sx);
      const int x1 = std::clamp(static_cast<int>((x + 1) * sx), x0 + 1, page.width);
      std::array<int, 3> sum{};
      for (int py = y0; py < y1; ++py) {
        for (int px = x0; px < x1; ++px) {
          for (std::size_t c = 0; c < 3; ++c) {
            sum[c] += page.pixels[pixel_index(px, py, page.width) * 3 + c];
          }
        }
      }
      const int count = (x1 - x0) * (y1 - y0);
      for (std::size_t c = 0; c < 3; ++c) {
        out.pixels[pixel_index(x, y, width) * 3 + c] = static_cast<std::uint8_t>(sum[c] / count);
      }
    }
  }
  return out;
}

/** Fills the part of `box` that lies inside the image. */
void fill(RgbImage& image, const PixelBox& box, Rgb color) {
  for (int y = std::max(0, box.y); y < std::min(image.height, box.bottom()); ++y) {
    for (int x = std::max(0, box.x); x < std::min(image.width, box.right()); ++x) {
      const auto index = pixel_index(x, y, image.width) * 3;
      image.pixels[index] = color.r;
      image.pixels[index + 1] = color.g;
      image.pixels[index + 2] = color.b;
    }
  }
}

void outline(RgbImage& image, const PixelBox& box, int thickness, Rgb color) {
  fill(image, {box.x, box.y, box.width, thickness}, color);
  fill(image, {box.x, box.bottom() - thickness, box.width, thickness}, color);
  fill(image, {box.x, box.y, thickness, box.height}, color);
  fill(image, {box.right() - thickness, box.y, thickness, box.height}, color);
}

bool overlaps(const PixelBox& a, const PixelBox& b) {
  return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

/**
 * Draws the region number in a filled tag on one of the box's corners: above its top-left where
 * there's room, else the first corner whose tag covers no tag drawn before, since boxes may overlap.
 */
void number_tag(RgbImage& image, const PixelBox& box, int number, std::vector<PixelBox>& placed) {
  const std::string digits = std::to_string(number);
  const int digit_advance = (glyph_width + 1) * font_scale;
  const int width = static_cast<int>(digits.size()) * digit_advance - font_scale + 2 * label_padding;
  const int height = glyph_height * font_scale + 2 * label_padding;
  const auto at = [&](int x, int y) {
    return PixelBox{std::clamp(x, 0, std::max(0, image.width - width)),
                    std::clamp(y, 0, std::max(0, image.height - height)), width, height};
  };
  const std::array<PixelBox, 5> corners{
      at(box.x, box.y - height >= 0 ? box.y - height : box.y), at(box.x, box.y), at(box.right() - width, box.y - height),
      at(box.x, box.bottom()), at(box.right() - width, box.bottom())};
  const auto free = std::ranges::find_if(corners, [&placed](const PixelBox& corner) {
    return std::ranges::none_of(placed, [&corner](const PixelBox& other) { return overlaps(corner, other); });
  });
  const PixelBox tag = free != corners.end() ? *free : corners.front();
  placed.push_back(tag);
  fill(image, tag, mark_color);
  for (std::size_t i = 0; i < digits.size(); ++i) {
    const auto& glyph = digit_glyphs[static_cast<std::size_t>(digits[i] - '0')];
    const int left = tag.x + label_padding + static_cast<int>(i) * digit_advance;
    for (int row = 0; row < glyph_height; ++row) {
      for (int column = 0; column < glyph_width; ++column) {
        if ((glyph[static_cast<std::size_t>(row)] >> (glyph_width - 1 - column) & 1U) != 0) {
          fill(image, {left + column * font_scale, tag.y + label_padding + row * font_scale, font_scale, font_scale},
               label_text_color);
        }
      }
    }
  }
}

}  // namespace

image::Bytes MarkedImage::render(const RgbImage& page, std::span<const Region> regions) const {
  const double scale = static_cast<double>(long_side) / std::max(page.width, page.height);
  RgbImage marked = resize(page, static_cast<int>(std::lround(page.width * scale)),
                           static_cast<int>(std::lround(page.height * scale)));
  std::vector<PixelBox> boxes;
  for (const auto& region : regions) {
    const int left = static_cast<int>(std::floor(region.box.x * scale)) - box_padding - outline_thickness;
    const int top = static_cast<int>(std::floor(region.box.y * scale)) - box_padding - outline_thickness;
    const int right = static_cast<int>(std::ceil(region.box.right() * scale)) + box_padding + outline_thickness;
    const int bottom = static_cast<int>(std::ceil(region.box.bottom() * scale)) + box_padding + outline_thickness;
    boxes.push_back({left, top, right - left, bottom - top});
    outline(marked, boxes.back(), outline_thickness, mark_color);
  }
  // Tags go on after every outline, so no outline crosses a number.
  std::vector<PixelBox> placed;
  for (std::size_t i = 0; i < regions.size(); ++i) {
    number_tag(marked, boxes[i], regions[i].number, placed);
  }
  return image::encode_jpeg(marked);
}

}  // namespace inkcast::ink
