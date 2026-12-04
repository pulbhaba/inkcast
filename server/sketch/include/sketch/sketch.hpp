#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace inkcast::sketch {

/** One piece of ink, row by row with no padding: a nonzero byte is ink. It views bytes it doesn't own. */
struct Bitmap {
  int width = 0;
  int height = 0;
  std::span<const std::uint8_t> bits;
};

/** A position in a bitmap, in pixels; (x, y) is the centre of the pixel in column x and row y. */
struct Point {
  double x = 0;
  double y = 0;
};

/**
 * What a drawing is. The closed shapes are rectangle to star; line, arrow, curve and elbow are
 * open strokes. A curve bends smoothly one way, like an arc; an elbow runs along the bitmap's axes
 * with one or two right-angled corners. Curves and elbows may carry arrowheads, as arrows do.
 */
enum class Kind { unknown, rectangle, ellipse, diamond, triangle, pentagon, hexagon, star, line, arrow, curve, elbow };

/** What the ink is. Anything the recogniser isn't sure of is `unknown`, never a guess. */
struct Recognition {
  Kind kind = Kind::unknown;
  /** For an open stroke (a line, arrow, curve or elbow), the ends of its stroke, in the bitmap's pixels; (0, 0) otherwise. */
  Point start;
  Point end;
  /** For an arrow, which ends carry a head, at least one; for a curve or an elbow, which do, if any. */
  bool head_at_start = false;
  bool head_at_end = false;
  /**
   * For a curve or an elbow, a few points along the stroke from `start` to `end`, in the bitmap's
   * pixels: an elbow's ends and corners, or five points evenly along a curve. Empty otherwise.
   */
  std::vector<Point> path;
  /**
   * For a closed shape, the shape as fitted to the stroke's centre line: its centre, in the bitmap's
   * pixels, and its size before it is turned. The shape fills that box as `outline` lays it out.
   */
  Point centre;
  double width = 0;
  double height = 0;
  /**
   * For a closed shape, how far it is turned clockwise (y runs down) about its centre, in degrees.
   * A shape that looks the same turned by some angle (a pentagon by 72, a hexagon by 60) is reported
   * within half that angle of upright, a triangle within 180, and a rectangle, ellipse or diamond
   * within `max_tilt_degrees`.
   */
  double rotation_degrees = 0;
  /** How well the ink matches the kind, from 0 to 1; 0 when the kind is unknown. */
  double fit = 0;
};

/**
 * Recognises a single hand-drawn rectangle, ellipse, diamond, triangle, pentagon, hexagon, star,
 * straight line, arrow, curve or elbow in a bitmap of pencil strokes. Strokes may wobble, corners may
 * be rounded or overshoot, and a closed shape may not quite close. Several separate pieces of ink,
 * ink inside a shape, handwriting, zigzags and anything else are `unknown`. Rectangles, ellipses and
 * diamonds are axis-aligned, give or take `max_tilt_degrees`; the other closed shapes may be turned
 * any way.
 */
struct Recogniser {
  /** Ink whose bounding box is smaller than this on its longer side is a dot, not a shape. */
  int min_size = 24;
  /** Gaps up to this fraction of the ink's mean side are bridged: strokes that don't quite meet, a shape that doesn't quite close. */
  double max_gap = 0.1;
  /** How far a shape may be turned from upright. */
  double max_tilt_degrees = 10;
  /** A closed shape's inside must overlap its kind's outline by at least this (intersection over union). */
  double min_shape_fit = 0.82;
  /** A diamond or an ellipse must also overlap its outline by this much more than the other kinds'. */
  double min_fit_margin = 0.08;
  /** A rectangle fills at least this much of its box's corners (each 0.3 of the sides)... */
  double min_corner_fill = 0.35;
  /** ...and an ellipse at most this much; a rounded square in between is unknown. */
  double max_ellipse_corner_fill = 0.15;
  /** A bitmap larger than this on its longer side is read at a coarser scale, to keep the work small. */
  int max_working_size = 200;
  /** A line's stroke may stray from straight by this fraction of its length, beyond its own width. */
  double max_bend = 0.025;
  /** A triangle, pentagon or hexagon must overlap its outline by at least this... */
  double min_polygon_fit = 0.8;
  /** ...and a star, whose narrow points lose most to the pen's width, by at least this... */
  double min_star_fit = 0.7;
  /** ...and each by this much more than any other kind. */
  double min_polygon_margin = 0.05;
  /** A curve bends by at least this much from one end to the other... */
  double min_curve_degrees = 25;
  /** ...and by no more than this; an open arc bending further is unknown... */
  double max_curve_degrees = 65;
  /** ...unless it carries an arrowhead, which marks it as a connector. */
  double max_curved_arrow_degrees = 120;
  /** An elbow's legs may lean this far from the bitmap's axes. */
  double max_elbow_lean_degrees = 15;

  [[nodiscard]] Recognition recognise(const Bitmap& ink) const;
};

/** One pen stroke: the centre line of its ink, point by point in drawing order, in the bitmap's pixels. */
struct Stroke {
  std::vector<Point> points;
  /**
   * Whether the stroke comes back round to where it started (a circle, a box drawn in one go); its
   * last point is then near its first, not a repeat of it.
   */
  bool closed = false;
};

/** The pen strokes found in a bitmap, longest first, and the width of the pen. */
struct Tracing {
  std::vector<Stroke> strokes;
  /** The ink's stroke width in pixels; 0 when there is no ink. */
  double stroke_width = 0;
};

/**
 * Recovers the pen strokes in a bitmap of ink, with no model: thins the ink to lines, merges the
 * pixels where lines meet into one junction, prunes the short spurs thinning leaves, continues each
 * line through the straightest branch at a junction, and bridges small gaps between ends that point
 * at each other. A shape with an arrow drawn up to it comes out as separate strokes; writing may
 * break into many short ones. Lengths are in stroke widths, so the defaults suit any scale.
 */
struct Tracer {
  /** A branch shorter than this, with a free end, is a thinning spur and is dropped. */
  double max_spur_widths = 2.5;
  /** At a junction a line continues into a branch only if it turns by no more than this. */
  double max_turn_degrees = 80;
  /** Two ends this close or closer may be bridged into one stroke... */
  double max_gap_widths = 8;
  /** ...when each end points at the other within this angle. */
  double max_gap_angle_degrees = 20;
  /** Strokes shorter than this are specks and are dropped. */
  double min_length_widths = 2;

  [[nodiscard]] Tracing trace(const Bitmap& ink) const;
};

/** The kind's lowercase name, such as "rectangle". */
[[nodiscard]] std::string_view name(Kind kind);

/**
 * The outline of a triangle, pentagon, hexagon or star, corner by corner clockwise, laid out to fill
 * the box from -1 to 1 each way with y running down; empty for other kinds. The triangle has its apex
 * at the top middle and its base along the bottom; the pentagon and the five-pointed star are regular,
 * point up; the hexagon is regular with flat top and bottom. Each is then stretched to the box.
 */
[[nodiscard]] std::span<const Point> outline(Kind kind);

}  // namespace inkcast::sketch
