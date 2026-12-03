#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <variant>

#include "image/image.hpp"

namespace inkcast::image {

/** JPEG quality, 1 (smallest) to 100 (best). */
struct JpegQuality {
  int percent = 0;
};

/** Quality used for every JPEG the server writes: the plan's 0.7. */
inline constexpr JpegQuality default_jpeg_quality{70};

struct DecodeError {
  std::string message;
};

using DecodeResult = std::variant<RgbImage, DecodeError>;

/** Decodes a JPEG held in memory. Anything else, or an image over 8192 px a side, is a DecodeError. */
DecodeResult decode_jpeg(std::span<const std::uint8_t> jpeg);

/** Encodes to a JPEG in memory. */
Bytes encode_jpeg(const RgbImage& image, JpegQuality quality = default_jpeg_quality);

/** Encodes a greyscale image to a PNG in memory. */
Bytes encode_png(const GrayImage& image);

}  // namespace inkcast::image
