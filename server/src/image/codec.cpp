#include "image/codec.hpp"

#include <limits>
#include <memory>

// stb works on memory only here: the file I/O stays with the callers.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

namespace inkcast::image {

namespace {

constexpr int rgb_channels = 3;

void append_bytes(void* context, void* data, int size) {
  auto* out = static_cast<Bytes*>(context);
  const auto* begin = static_cast<const std::uint8_t*>(data);
  out->insert(out->end(), begin, begin + size);
}

struct StbFree {
  void operator()(stbi_uc* pixels) const { stbi_image_free(pixels); }
};

}  // namespace

DecodeResult decode_jpeg(std::span<const std::uint8_t> jpeg) {
  if (jpeg.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    return DecodeError{"image too large"};
  }
  int width = 0;
  int height = 0;
  int channels_in_file = 0;
  const std::unique_ptr<stbi_uc, StbFree> pixels(stbi_load_from_memory(
      jpeg.data(), static_cast<int>(jpeg.size()), &width, &height, &channels_in_file, rgb_channels));
  if (!pixels) {
    return DecodeError{stbi_failure_reason()};
  }
  const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * rgb_channels;
  return RgbImage{width, height, Bytes(pixels.get(), pixels.get() + size)};
}

Bytes encode_jpeg(const RgbImage& image, JpegQuality quality) {
  Bytes out;
  stbi_write_jpg_to_func(append_bytes, &out, image.width, image.height, rgb_channels, image.pixels.data(),
                         quality.percent);
  return out;
}

Bytes encode_png(const GrayImage& image) {
  Bytes out;
  stbi_write_png_to_func(append_bytes, &out, image.width, image.height, 1, image.pixels.data(), image.width);
  return out;
}

}  // namespace inkcast::image
