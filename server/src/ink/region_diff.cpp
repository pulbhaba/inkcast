#include "ink/region_diff.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <optional>
#include <utility>

#include "image/components.hpp"
#include "ink/drawing_split.hpp"

namespace inkcast::ink {

namespace {

using image::Mask;
using image::pixel_index;

/** Square dilation by `radius`, done as a horizontal then a vertical pass. */
Mask dilate(const Mask& mask, int radius) {
  auto pass = [radius](const Mask& in, int step_x, int step_y) {
    Mask out{in.width, in.height, image::Bytes(in.bits.size(), 0)};
    for (int y = 0; y < in.height; ++y) {
      for (int x = 0; x < in.width; ++x) {
        for (int d = -radius; d <= radius; ++d) {
          const int nx = x + d * step_x;
          const int ny = y + d * step_y;
          if (nx >= 0 && ny >= 0 && nx < in.width && ny < in.height && in.bits[pixel_index(nx, ny, in.width)] != 0) {
            out.bits[pixel_index(x, y, in.width)] = 1;
            break;
          }
        }
      }
    }
    return out;
  };
  return pass(pass(mask, 1, 0), 0, 1);
}

bool same_size(const InkMask& a, const InkMask& b) {
  return a.ink.width == b.ink.width && a.ink.height == b.ink.height && a.paper.columns == b.paper.columns &&
         a.paper.rows == b.paper.rows;
}

std::optional<PageDisturbed> disturbance(const RegionDiff& settings, const PaperGrid& previous,
                                         const PaperGrid& current) {
  int changed = 0;
  int darkened = 0;
  for (std::size_t i = 0; i < current.brightness.size(); ++i) {
    const double before = std::max(1, int{previous.brightness[i]});
    const double relative = (current.brightness[i] - before) / before;
    changed += relative > settings.paper_change || relative < -settings.paper_change ? 1 : 0;
    darkened += relative < -settings.occluded_darkening ? 1 : 0;
  }
  const double cells = static_cast<double>(current.brightness.size());
  if (changed / cells > settings.lighting_page_fraction) {
    return PageDisturbed{Disturbance::lighting, changed / cells};
  }
  if (darkened / cells > settings.occlusion_page_fraction) {
    return PageDisturbed{Disturbance::occlusion, darkened / cells};
  }
  return std::nullopt;
}

}  // namespace

RegionChange RegionDiff::new_regions(const InkMask& previous, const InkMask& current,
                                     std::span<const Region> known) const {
  const bool comparable = same_size(previous, current);
  if (comparable) {
    if (auto disturbed = disturbance(*this, previous.paper, current.paper)) {
      return *disturbed;
    }
  }
  Mask fresh = current.ink;
  if (comparable) {
    const Mask old_ink = dilate(previous.ink, jitter_pixels);
    for (std::size_t i = 0; i < fresh.bits.size(); ++i) {
      fresh.bits[i] = old_ink.bits[i] != 0 ? 0 : fresh.bits[i];
    }
  }
  const auto labelled = image::label_components(fresh);
  // Edge fragments and specks are dropped; only the ink kept is split into regions.
  std::vector<bool> keep(labelled.components.size());
  int total = 0;
  for (std::size_t c = 0; c < keep.size(); ++c) {
    const auto& box = labelled.components[c].box;
    const bool at_edge = box.x < border_pixels || box.y < border_pixels || box.right() > fresh.width - border_pixels ||
                         box.bottom() > fresh.height - border_pixels;
    keep[c] = labelled.components[c].pixel_count >= min_fragment_pixels && !at_edge;
    total += keep[c] ? labelled.components[c].pixel_count : 0;
  }
  if (total < min_new_ink_pixels) {
    return NoChange{total};
  }
  // Specks don't become ink of a region, but they help close a faint shape's outline.
  Mask kept{fresh.width, fresh.height, image::Bytes(fresh.bits.size(), 0)};
  Mask walls = kept;
  for (std::size_t i = 0; i < kept.bits.size(); ++i) {
    const auto label = labelled.labels[i];
    if (label > 0) {
      const auto& component = labelled.components[static_cast<std::size_t>(label - 1)];
      kept.bits[i] = keep[static_cast<std::size_t>(label - 1)] ? 1 : 0;
      walls.bits[i] = kept.bits[i] != 0 || component.pixel_count < min_fragment_pixels ? 1 : 0;
    }
  }
  auto drawings = split_drawings(*this, kept, walls, comparable ? &previous.ink : nullptr, known);
  std::vector<std::size_t> order(drawings.size());
  std::iota(order.begin(), order.end(), std::size_t{0});
  std::ranges::sort(order, [&drawings](std::size_t a, std::size_t b) {
    const auto& x = drawings[a].box;
    const auto& y = drawings[b].box;
    return x.y != y.y ? x.y < y.y : x.x < y.x;
  });
  int next = 1;
  for (const auto& region : known) {
    next = std::max(next, region.number + 1);
  }
  std::vector<int> number(drawings.size());
  for (const auto i : order) {
    number[i] = next++;
  }
  NewRegions result{.regions = {}, .new_ink_pixels = total, .new_ink = std::move(fresh)};
  for (const auto i : order) {
    auto& drawing = drawings[i];
    const auto inside =
        drawing.inside_drawing ? std::optional<int>(number[*drawing.inside_drawing]) : drawing.inside_known;
    result.regions.push_back({number[i], drawing.box, drawing.pixel_count, std::move(drawing.ink), inside});
  }
  return result;
}

}  // namespace inkcast::ink
