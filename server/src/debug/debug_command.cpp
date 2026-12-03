#include "debug/debug_command.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

#include "image/codec.hpp"
#include "ink/ink_extractor.hpp"
#include "ink/marked_image.hpp"
#include "ink/region_diff.hpp"
#include "util/overloaded.hpp"

namespace inkcast::debug {

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

std::optional<image::Bytes> read_file(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    return std::nullopt;
  }
  return image::Bytes{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const image::Bytes& bytes) {
  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!stream) {
    throw std::runtime_error("cannot write " + path.string());
  }
}

/** Ink black on white, as a PNG. */
image::Bytes mask_png(const image::Mask& mask) {
  image::GrayImage gray{mask.width, mask.height, image::Bytes(mask.bits.size())};
  for (std::size_t i = 0; i < mask.bits.size(); ++i) {
    gray.pixels[i] = mask.bits[i] != 0 ? 0 : 255;
  }
  return image::encode_png(gray);
}

/** Times each stage and prints them as "decode 12.3 ms, ink 20.1 ms, ...". */
class StageTimer {
 public:
  void lap(const char* stage) {
    const auto now = Clock::now();
    out_ << (out_.tellp() > 0 ? ", " : "") << stage << ' ' << std::fixed << std::setprecision(1)
         << std::chrono::duration<double, std::milli>(now - last_).count() << " ms";
    last_ = now;
  }
  [[nodiscard]] std::string text() const { return out_.str(); }

 private:
  Clock::time_point last_ = Clock::now();
  std::ostringstream out_;
};

/** -Wswitch fails the build if a cause has no case. */
std::string_view cause_text(ink::Disturbance cause) {
  switch (cause) {
    case ink::Disturbance::lighting: return "lighting changed";
    case ink::Disturbance::occlusion: return "page covered";
  }
  return {};
}

std::string describe(const ink::RegionChange& change) {
  std::ostringstream out;
  std::visit(Overloaded{
                 [&out](const ink::NewRegions& found) {
                   out << found.regions.size() << " new region(s), " << found.new_ink_pixels << " px of new ink:";
                   for (const auto& region : found.regions) {
                     out << " #" << region.number << " at " << region.box.x << ',' << region.box.y << ' '
                         << region.box.width << 'x' << region.box.height << " (" << region.pixel_count << " px)";
                   }
                 },
                 [&out](const ink::NoChange& none) { out << "no change (" << none.new_ink_pixels << " px of new ink)"; },
                 [&out](const ink::PageDisturbed& disturbed) {
                   out << "skipped, " << cause_text(disturbed.cause) << " (" << std::fixed << std::setprecision(0)
                       << disturbed.changed_fraction * 100 << "% of the page)";
                 },
             },
             change);
  return out.str();
}

}  // namespace

int run_debug(const DebugOptions& options) {
  fs::create_directories(options.out_dir);
  const ink::InkExtractor extractor;
  const ink::RegionDiff diff;
  const ink::MarkedImage marker;
  std::optional<ink::InkMask> accepted;
  std::vector<ink::Region> known;
  int failures = 0;
  for (std::size_t i = 0; i < options.photos.size(); ++i) {
    char prefix[24];  // room for any size_t, which GCC 14 checks under -Werror
    std::snprintf(prefix, sizeof prefix, "%02zu", i + 1);
    const auto& photo = options.photos[i];
    std::cout << prefix << ' ' << photo.filename().string() << ": ";
    StageTimer timer;
    const auto jpeg = read_file(photo);
    if (!jpeg) {
      std::cout << "cannot read the file\n";
      ++failures;
      continue;
    }
    auto decoded = image::decode_jpeg(*jpeg);
    if (const auto* error = std::get_if<image::DecodeError>(&decoded)) {
      std::cout << "not a JPEG we can read (" << error->message << ")\n";
      ++failures;
      continue;
    }
    const auto& page = std::get<image::RgbImage>(decoded);
    timer.lap("decode");
    auto mask = extractor.extract(page);
    timer.lap("ink");
    const auto previous = accepted.value_or(ink::without_ink(mask));
    const auto change = diff.new_regions(previous, mask, known);
    timer.lap("diff");
    const auto* found = std::get_if<ink::NewRegions>(&change);
    const auto marked = marker.render(page, found != nullptr ? std::span<const ink::Region>(found->regions)
                                                             : std::span<const ink::Region>());
    timer.lap("mark");
    write_file(options.out_dir / (std::string(prefix) + "-marked.jpg"), marked);
    write_file(options.out_dir / (std::string(prefix) + "-mask.png"), mask_png(mask.ink));
    std::cout << describe(change) << " | " << timer.text() << '\n';
    // As the server will: new ink is accepted; with no change, only the paper is taken on, so slow
    // lighting drift doesn't build up into a "lighting changed" skip; a disturbed page changes nothing.
    std::visit(Overloaded{
                   [&](const ink::NewRegions& regions) {
                     known.insert(known.end(), regions.regions.begin(), regions.regions.end());
                     accepted = std::move(mask);
                   },
                   [&](const ink::NoChange&) { accepted = ink::InkMask{previous.ink, std::move(mask.paper)}; },
                   [](const ink::PageDisturbed&) {},
               },
               change);
  }
  std::cout << "Wrote " << options.out_dir.string() << '\n';
  return failures == 0 ? 0 : 1;
}

}  // namespace inkcast::debug
