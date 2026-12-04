#pragma once

#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "image/image.hpp"
#include "ink/ink_mask.hpp"
#include "sketch/sketch.hpp"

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
 * Compares a page's ink with the last accepted page's and splits the new ink into drawings. Ink
 * within `jitter_pixels` of old ink is old, which absorbs the registration jitter of the phone's page
 * flattening. Fragments touching the page's edge are dropped. The new ink is traced into pen strokes;
 * a closed stroke big enough to be a shape keeps the ink along it as its outline, and so does paper
 * the ink encloses once small gaps are closed, for a shape too faint to trace in one stroke. Ink
 * leaving an outline (an arrow, a connector) is a region of its own. Fragments a traced stroke runs across, such
 * as a broken shaft the tracer bridged, are one region, and so are an arrowhead's barbs cut from their
 * shaft. Ink inside a shape is apart from it, marked `inside_of` that shape (or an old shape from
 * `known`), and all the letter-sized ink inside one shape is one region, so a ring with its digit is
 * one. Elsewhere letter-sized fragments are grouped when their boxes come within `merge_gap_pixels`,
 * so the letters of a word become one region; bigger fragments stay regions of their own.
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
  /** How strokes are traced; its gap settings decide which broken strokes join into one. */
  sketch::Tracer tracer;
  /** A closed stroke at least this long on its longer side is a shape; smaller loops are letters or rings. */
  int min_shape_pixels = 160;
  /** Ink within this many stroke widths (plus a pixel) of a shape's traced centre line is its outline. */
  double outline_widths = 1.0;
  /**
   * A piece left over that lies wholly within this many stroke widths of a shape's outline is part
   * of it (a wobble, an overshoot), and so is a speck no bigger than twice that beside it, or a piece
   * outside the shape with at least `min_crumb_fraction` of its ink that close (a side gone over twice).
   */
  double crumb_widths = 4;
  double min_crumb_fraction = 0.8;
  /**
   * Paper that ink encloses once the ink is thickened by this many stroke widths (closing gaps up to
   * twice that) is a shape too, when no closed stroke accounts for it: a circle with a faint side the
   * tracer couldn't follow. Specks count as ink here, since a faint side is often a row of them.
   */
  double close_gap_widths = 5;
  /** Such a hole whose outline is more than this fraction another shape's is not a shape of its own. */
  double max_shared_outline = 0.25;
  /** A piece no longer than this many stroke widths, apart from a shaft, is its arrowhead or one of its barbs... */
  double max_barb_widths = 30;
  /** ...when it comes within this many stroke widths of one of the shaft's ends. */
  double barb_gap_widths = 8;
  /** An old shape is a known region's when their boxes overlap by at least this (intersection over union). */
  double min_known_shape_overlap = 0.5;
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
