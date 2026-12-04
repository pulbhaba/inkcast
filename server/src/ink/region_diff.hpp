#pragma once

#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "image/image.hpp"
#include "ink/ink_mask.hpp"

namespace inkcast::ink {

/** A group of new ink. Numbers run 1, 2, 3... over a session; its protocol RegionId is the number in decimal. */
struct Region {
  int number = 0;
  image::PixelBox box;
  int pixel_count = 0;
  /**
   * This region's own ink, `box.width` by `box.height`, 1 where the ink is. Boxes may overlap (an
   * arrow drawn up to a circle, writing inside a box) but two regions never share an ink pixel, so
   * read a region's ink from here, not by cutting its box from the page. Empty when the region came
   * from somewhere that had no mask, such as an old region the session remembers only for numbering.
   */
  image::Mask ink;
  /**
   * The number of the region whose closed shape encloses this one, when this region lies inside a
   * shape: writing or a ring inside a circle. It may be a region of this frame or an earlier one
   * (board objects keep their region ids), so the planner can make it that shape's label.
   */
  std::optional<int> inside_of;
};

/** Enough new ink to ask the model about, grouped into numbered regions. */
struct NewRegions {
  std::vector<Region> regions;
  int new_ink_pixels = 0;
  /**
   * The new ink over the whole page: the page's ink less anything within the jitter of old ink. A
   * region's box cut from it holds that region's own new ink, without old ink it touches.
   */
  image::Mask new_ink;
};

/** Too little new ink to bother with: the frame stops here. */
struct NoChange {
  int new_ink_pixels = 0;
};

enum class Disturbance {
  /** The paper got brighter or darker across much of the page. */
  lighting,
  /** Something dark and large (a hand, a sleeve, a phone) covers part of the page. */
  occlusion,
};

/** The page itself changed rather than the ink on it, so the caller skips the frame. */
struct PageDisturbed {
  Disturbance cause = Disturbance::lighting;
  /** Fraction of the page's paper cells that changed in the way `cause` describes. */
  double changed_fraction = 0;
};

using RegionChange = std::variant<NewRegions, NoChange, PageDisturbed>;

/**
 * Compares a page's ink with the last accepted page's. Ink within `jitter_pixels` of old ink is old,
 * which absorbs the registration jitter of the phone's page flattening. Fragments touching the page's
 * edge are dropped. Letter-sized fragments are grouped when their boxes come within
 * `merge_gap_pixels`, so the letters of a word become one region; bigger fragments (shapes, lines,
 * arrows) stay regions of their own, so a diagram whose arrows touch its shapes isn't one region.
 */
struct RegionDiff {
  int jitter_pixels = 2;
  /** Fragments smaller than this are edge noise, not ink. */
  int min_fragment_pixels = 20;
  /** About 9 mm on a 1600 px A4 page: the gap between letters of a word, not between two shapes. */
  int merge_gap_pixels = 48;
  /** A fragment no wider and no taller than this (about 3 cm on a 1600 px A4 page) is letter-sized and may join a word. */
  int max_letter_pixels = 160;
  /**
   * A fragment this close to the page's edge is the table or a shadow showing past page corners set
   * a little outside the paper, not drawing.
   */
  int border_pixels = 3;
  /** Less new ink than this in total is NoChange. */
  int min_new_ink_pixels = 150;
  /** A paper cell whose brightness moved by more than this fraction counts as changed... */
  double paper_change = 0.12;
  /** ...and when more than this fraction of cells changed, the lighting changed. */
  double lighting_page_fraction = 0.35;
  /** A paper cell that got this much darker is covered by something... */
  double occluded_darkening = 0.3;
  /** ...and when more than this fraction of cells are covered, something is over the page. */
  double occlusion_page_fraction = 0.01;

  /**
   * The new ink in `current` relative to `previous`, numbered after the largest number in `known`.
   * A `previous` of another size is ignored, so all of `current`'s ink is new.
   */
  [[nodiscard]] RegionChange new_regions(const InkMask& previous, const InkMask& current,
                                         std::span<const Region> known) const;
};

}  // namespace inkcast::ink
