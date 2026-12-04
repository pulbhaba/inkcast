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

/**
 * Groups letter-sized fragments whose own boxes come within `settings.merge_gap_pixels`. Distances are
 * between the fragments, never the growing group, so one group can't swallow its neighbours' space.
 */
std::vector<image::Component> group_letters(const RegionDiff& settings, const std::vector<image::Component>& fragments) {
  const auto letter = [&](const image::Component& c) {
    return c.box.width <= settings.max_letter_pixels && c.box.height <= settings.max_letter_pixels;
  };
  std::vector<std::size_t> parent(fragments.size());
  for (std::size_t i = 0; i < parent.size(); ++i) {
    parent[i] = i;
  }
  const auto root = [&parent](std::size_t i) {
    while (parent[i] != i) {
      parent[i] = parent[parent[i]];
      i = parent[i];
    }
    return i;
  };
  for (std::size_t i = 0; i < fragments.size(); ++i) {
    for (std::size_t j = i + 1; j < fragments.size(); ++j) {
      if (letter(fragments[i]) && letter(fragments[j]) &&
          gap(fragments[i].box, fragments[j].box) <= settings.merge_gap_pixels) {
        parent[root(j)] = root(i);
      }
    }
  }
  std::vector<std::optional<image::Component>> groups(fragments.size());
  for (std::size_t i = 0; i < fragments.size(); ++i) {
    auto& group = groups[root(i)];
    group = group ? image::Component{enclosing(group->box, fragments[i].box), group->pixel_count + fragments[i].pixel_count}
                  : fragments[i];
  }
  std::vector<image::Component> result;
  for (auto& group : groups) {
    if (group) {
      result.push_back(*group);
    }
  }
  return result;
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
  std::erase_if(fragments, [this, &fresh](const image::Component& c) {
    const bool at_edge = c.box.x < border_pixels || c.box.y < border_pixels ||
                         c.box.right() > fresh.width - border_pixels || c.box.bottom() > fresh.height - border_pixels;
    return c.pixel_count < min_fragment_pixels || at_edge;
  });
  int total = 0;
  for (const auto& fragment : fragments) {
    total += fragment.pixel_count;
  }
  if (total < min_new_ink_pixels) {
    return NoChange{total};
  }
  auto groups = group_letters(*this, fragments);
  std::ranges::sort(groups, [](const auto& a, const auto& b) {
    return a.box.y != b.box.y ? a.box.y < b.box.y : a.box.x < b.box.x;
  });
  int next = 1;
  for (const auto& region : known) {
    next = std::max(next, region.number + 1);
  }
  NewRegions result{.regions = {}, .new_ink_pixels = total, .new_ink = std::move(fresh)};
  for (const auto& group : groups) {
    result.regions.push_back({next++, group.box, group.pixel_count, {}, {}});
  }
  return result;
}

}  // namespace inkcast::ink
