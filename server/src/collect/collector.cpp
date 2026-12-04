#include "collect/collector.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <exception>
#include <fstream>
#include <iostream>
#include <system_error>
#include <utility>

#include "image/codec.hpp"

namespace inkcast::collect {

namespace {

namespace fs = std::filesystem;

/** The photo crop reaches this many stroke widths past the drawing's box. */
constexpr double photo_margin_widths = 4;

/** `time` broken down in local time or UTC; localtime and gmtime aren't thread-safe, and MSVC has its own safe ones. */
std::tm broken_down(std::chrono::system_clock::time_point time, bool local) {
  const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
  std::tm parts{};
#ifdef _WIN32
  if (local) {
    localtime_s(&parts, &seconds);
  } else {
    gmtime_s(&parts, &seconds);
  }
#else
  if (local) {
    localtime_r(&seconds, &parts);
  } else {
    gmtime_r(&seconds, &parts);
  }
#endif
  return parts;
}

std::string formatted(std::chrono::system_clock::time_point time, bool local, const char* format) {
  const std::tm parts = broken_down(time, local);
  char text[32];
  const std::size_t length = std::strftime(text, sizeof text, format, &parts);
  return {text, length};
}

double tenth(double value) { return std::round(value * 10) / 10; }

image::RgbImage crop(const image::RgbImage& page, const image::PixelBox& box) {
  image::RgbImage out{box.width, box.height, image::Bytes(3 * static_cast<std::size_t>(box.width) * box.height)};
  for (int y = 0; y < box.height; ++y) {
    const auto from = page.pixels.begin() + static_cast<std::ptrdiff_t>(3 * image::pixel_index(box.x, box.y + y, page.width));
    std::copy_n(from, 3 * box.width, out.pixels.begin() + static_cast<std::ptrdiff_t>(3 * image::pixel_index(0, y, box.width)));
  }
  return out;
}

image::GrayImage ink_image(const image::Mask& ink) {
  image::GrayImage out{ink.width, ink.height, image::Bytes(ink.bits.size())};
  std::ranges::transform(ink.bits, out.pixels.begin(), [](std::uint8_t bit) -> std::uint8_t { return bit != 0 ? 255 : 0; });
  return out;
}

bool write_file(const fs::path& path, const auto& bytes) {
  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!stream) {
    std::clog << "inkcast: cannot write " << path.string() << ", drawing not collected\n";
    return false;
  }
  return true;
}

}  // namespace

std::string folder_name(std::chrono::system_clock::time_point time) { return formatted(time, true, "%Y%m%d-%H%M%S"); }

std::string utc_time(std::chrono::system_clock::time_point time) { return formatted(time, false, "%Y-%m-%dT%H:%M:%SZ"); }

std::string drawing_name(std::int64_t seq, int region) {
  char text[48];
  std::snprintf(text, sizeof text, "%04lld-r%d", static_cast<long long>(seq), region);
  return text;
}

image::PixelBox grown_box(const image::PixelBox& box, int margin, int width, int height) {
  const int left = std::max(0, box.x - margin);
  const int top = std::max(0, box.y - margin);
  const int right = std::min(width, box.right() + margin);
  const int bottom = std::min(height, box.bottom() + margin);
  return {.x = left, .y = top, .width = right - left, .height = bottom - top};
}

Drawing make_drawing(const std::string& folder, std::int64_t seq, const ink::Region& region, int page_width,
                     int page_height, std::chrono::system_clock::time_point saved_at) {
  const auto tracing =
      sketch::Tracer{}.trace({.width = region.ink.width, .height = region.ink.height, .bits = region.ink.bits});
  const double stroke_width = tenth(tracing.stroke_width);
  // A hair under, so a width such as 3.5 grows the box by 14, not 15 from rounding.
  const int margin = static_cast<int>(std::ceil(photo_margin_widths * stroke_width - 1e-6));
  const auto name = drawing_name(seq, region.number);
  return {
      .id = folder + "/" + name,
      .saved_at = utc_time(saved_at),
      .page_width = page_width,
      .page_height = page_height,
      .region = region.number,
      .box = region.box,
      .inside_of = region.inside_of,
      .photo = name + ".jpg",
      .photo_box = grown_box(region.box, margin, page_width, page_height),
      .ink = name + ".png",
      .stroke_width = stroke_width,
      .strokes = tracing.strokes,
  };
}

Collector::Collector(fs::path root, std::chrono::system_clock::time_point started)
    : folder_name_(folder_name(started)) {
  folder_ = std::move(root) / folder_name_;
}

int Collector::save(std::int64_t seq, const image::RgbImage& page, std::span<const ink::Region> regions) const {
  std::error_code error;
  fs::create_directories(folder_, error);
  if (error) {
    std::clog << "inkcast: cannot make " << folder_.string() << " (" << error.message() << "), drawings not collected\n";
    return 0;
  }
  int saved = 0;
  const auto now = std::chrono::system_clock::now();
  for (const auto& region : regions) {
    const bool has_ink = region.ink.width == region.box.width && region.ink.height == region.box.height &&
                         region.ink.bits.size() == static_cast<std::size_t>(region.box.width) * region.box.height;
    if (!has_ink || region.box.right() > page.width || region.box.bottom() > page.height) {
      continue;
    }
    try {
      const auto drawing = make_drawing(folder_name_, seq, region, page.width, page.height, now);
      const auto name = drawing_name(seq, region.number);
      // The drawing file last, so a listed drawing always has its pictures.
      if (write_file(folder_ / drawing.photo, image::encode_jpeg(crop(page, drawing.photo_box), image::JpegQuality{90})) &&
          write_file(folder_ / drawing.ink, image::encode_png(ink_image(region.ink))) &&
          write_file(folder_ / (name + ".json"), serialise(drawing))) {
        ++saved;
      }
    } catch (const std::exception& failure) {
      std::clog << "inkcast: cannot collect region " << region.number << " (" << failure.what() << ")\n";
    }
  }
  return saved;
}

}  // namespace inkcast::collect
