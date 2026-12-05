#include "debug/debug_command.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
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

#include "collect/collector.hpp"
#include "image/codec.hpp"
#include "ink/ink_extractor.hpp"
#include "ink/marked_image.hpp"
#include "ink/region_diff.hpp"
#include "interpret/local_interpreter.hpp"
#include "sketch/sketch.hpp"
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

/**
 * The traced strokes of the new ink over a faded copy of the page, each in its own colour, with a
 * dot where it starts, as a JPEG.
 */
image::Bytes strokes_jpeg(const image::RgbImage& page, const sketch::Tracing& tracing) {
  using Colour = std::array<std::uint8_t, 3>;
  constexpr std::array<Colour, 8> colours{{{230, 25, 75}, {60, 180, 75}, {0, 130, 200}, {245, 130, 48}, {145, 30, 180},
                                           {0, 160, 160}, {240, 50, 230}, {128, 96, 0}}};
  image::RgbImage out = page;
  for (auto& value : out.pixels) {
    value = static_cast<std::uint8_t>(165 + value * 90 / 255);
  }
  const auto dot = [&out](sketch::Point centre, int radius, const Colour& colour) {
    for (int y = static_cast<int>(centre.y) - radius; y <= static_cast<int>(centre.y) + radius; ++y) {
      for (int x = static_cast<int>(centre.x) - radius; x <= static_cast<int>(centre.x) + radius; ++x) {
        if (x >= 0 && y >= 0 && x < out.width && y < out.height &&
            std::hypot(x - centre.x, y - centre.y) <= radius + 0.5) {
          const auto at = static_cast<std::ptrdiff_t>(3 * image::pixel_index(x, y, out.width));
          std::copy(colour.begin(), colour.end(), out.pixels.begin() + at);
        }
      }
    }
  };
  for (std::size_t s = 0; s < tracing.strokes.size(); ++s) {
    const auto& points = tracing.strokes[s].points;
    const auto& colour = colours[s % colours.size()];
    for (std::size_t i = 0; i < points.size(); ++i) {
      // Join each point to the next, across the jumps at junctions and bridged gaps too.
      const auto& a = points[i];
      const auto& b = points[i + 1 < points.size() ? i + 1 : (tracing.strokes[s].closed ? 0 : i)];
      const int steps = std::max(1, static_cast<int>(std::hypot(b.x - a.x, b.y - a.y)));
      for (int step = 0; step <= steps; ++step) {
        const double t = static_cast<double>(step) / steps;
        dot({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}, 1, colour);
      }
    }
    dot(points.front(), 4, colour);
  }
  return image::encode_jpeg(out, image::JpegQuality{90});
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
                         << region.box.width << 'x' << region.box.height << " (" << region.pixel_count << " px";
                     if (region.inside_of) {
                       out << ", inside #" << *region.inside_of;
                     }
                     out << ')';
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

/** One line per region: what `sketch` read, what the shape model said, and what the local reader took it for. */
void print_readings(const ink::NewRegions& found, const interpret::LocalInterpreter& reader) {
  interpret::InterpretInput input;
  input.regions = found.regions;
  input.new_ink = found.new_ink;
  for (const auto& region : found.regions) {
    const auto reading = reader.read_region(input, region);
    std::ostringstream out;
    out << "    #" << region.number << ": sketch " << sketch::name(reading.sketch_kind);
    if (reader.use_shape_model) {
      out << ", model ";
      if (!reading.guess) {
        out << "none";
      } else {
        out << (reading.guess->writing ? "writing" : std::string(sketch::name(reading.guess->kind))) << ' '
            << static_cast<int>(reading.guess->probability * 100 + 0.5F) << '%';
      }
    }
    out << " -> " << (reading.recognition.kind == sketch::Kind::unknown ? "ink as drawn" : sketch::name(reading.recognition.kind))
        << " (" << interpret::LocalInterpreter::describe(reading.decision) << ")\n";
    std::cout << out.str();
  }
}

}  // namespace

int run_debug(const DebugOptions& options) {
  fs::create_directories(options.out_dir);
  const ink::InkExtractor extractor;
  const ink::RegionDiff diff;
  const ink::MarkedImage marker;
  interpret::LocalInterpreter reader;
  reader.use_shape_model = !options.no_shape_model;
  std::optional<ink::InkMask> accepted;
  std::vector<ink::Region> known;
  std::optional<collect::Collector> collector;
  if (options.collect_dir) {
    collector.emplace(*options.collect_dir);
  }
  int collected = 0;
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
    const auto tracing = found != nullptr ? sketch::Tracer{}.trace({.width = found->new_ink.width,
                                                                    .height = found->new_ink.height,
                                                                    .bits = found->new_ink.bits})
                                          : sketch::Tracing{};
    timer.lap("strokes");
    write_file(options.out_dir / (std::string(prefix) + "-marked.jpg"), marked);
    write_file(options.out_dir / (std::string(prefix) + "-mask.png"), mask_png(mask.ink));
    write_file(options.out_dir / (std::string(prefix) + "-strokes.jpg"), strokes_jpeg(page, tracing));
    std::cout << describe(change) << ", " << tracing.strokes.size() << " stroke(s) | " << timer.text() << '\n';
    if (found != nullptr) {
      print_readings(*found, reader);
    }
    if (collector && found != nullptr) {
      collected += collector->save(static_cast<std::int64_t>(i + 1), page, found->regions);
    }
    // As the server will: new ink is accepted; with no change, only the paper is taken on, so slow
    // lighting drift doesn't build up into a "lighting changed" skip; a disturbed page changes nothing.
    std::visit(Overloaded{
                   [&](const ink::NewRegions& regions) {
                     for (const auto& region : regions.regions) {
                       known.push_back({region.number, region.box, region.pixel_count, {}, region.inside_of});
                     }
                     accepted = std::move(mask);
                   },
                   [&](const ink::NoChange&) { accepted = ink::InkMask{previous.ink, std::move(mask.paper)}; },
                   [](const ink::PageDisturbed&) {},
               },
               change);
  }
  std::cout << "Wrote " << options.out_dir.string() << '\n';
  if (collector) {
    std::cout << "Collected " << collected << " drawing(s) in " << collector->folder().string() << '\n';
  }
  return failures == 0 ? 0 : 1;
}

}  // namespace inkcast::debug
