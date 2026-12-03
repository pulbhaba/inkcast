#include "ink/region_diff.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>

#include "image/components.hpp"

namespace inkcast::ink {

namespace {

using image::Mask;
using image::pixel_index;
using image::PixelBox;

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

int gap(const PixelBox& a, const PixelBox& b) {
  const int dx = std::max(a.x, b.x) - std::min(a.right(), b.right());
  const int dy = std::max(a.y, b.y) - std::min(a.bottom(), b.bottom());
  return std::max({dx, dy, 0});
}

PixelBox enclosing(const PixelBox& a, const PixelBox& b) {
  const int x = std::min(a.x, b.x);
  const int y = std::min(a.y, b.y);
  return {x, y, std::max(a.right(), b.right()) - x, std::max(a.bottom(), b.bottom()) - y};
}

/** Merges fragments whose boxes come within `max_gap`, until no two are that close. */
std::vector<image::Component> merge_nearby(std::vector<image::Component> fragments, int max_gap) {
  for (bool merged = true; merged;) {
    merged = false;
    for (std::size_t i = 0; i < fragments.size() && !merged; ++i) {
      for (std::size_t j = i + 1; j < fragments.size() && !merged; ++j) {
        if (gap(fragments[i].box, fragments[j].box) <= max_gap) {
          fragments[i] = {enclosing(fragments[i].box, fragments[j].box),
                          fragments[i].pixel_count + fragments[j].pixel_count};
          fragments.erase(fragments.begin() + static_cast<std::ptrdiff_t>(j));
          merged = true;
        }
      }
    }
  }
  return fragments;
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
  std::vector<image::Component> fragments = image::label_components(fresh).components;
  std::erase_if(fragments, [this](const image::Component& c) { return c.pixel_count < min_fragment_pixels; });
  int total = 0;
  for (const auto& fragment : fragments) {
    total += fragment.pixel_count;
  }
  if (total < min_new_ink_pixels) {
    return NoChange{total};
  }
  auto groups = merge_nearby(std::move(fragments), merge_gap_pixels);
  std::ranges::sort(groups, [](const auto& a, const auto& b) {
    return a.box.y != b.box.y ? a.box.y < b.box.y : a.box.x < b.box.x;
  });
  int next = 1;
  for (const auto& region : known) {
    next = std::max(next, region.number + 1);
  }
  NewRegions result{.regions = {}, .new_ink_pixels = total, .new_ink = std::move(fresh)};
  for (const auto& group : groups) {
    result.regions.push_back({next++, group.box, group.pixel_count});
  }
  return result;
}

}  // namespace inkcast::ink
