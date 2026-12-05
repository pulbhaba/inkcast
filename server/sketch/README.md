# sketch

Recognises one hand-drawn rectangle, ellipse, diamond, triangle, pentagon, hexagon, star, straight line, arrow, curve or elbow in a bitmap of pencil strokes, and recovers the pen strokes in a bitmap of ink. The server uses it to read simple shapes when there is no model to ask. It is standard C++20 with no dependencies (doctest only for its tests) and includes nothing from the server.

## API

```cpp
#include "sketch/sketch.hpp"

using namespace inkcast::sketch;

std::vector<std::uint8_t> bits = ...;  // width * height bytes, row by row; nonzero is ink
const Recognition found = Recogniser{}.recognise({.width = width, .height = height, .bits = bits});
// found.kind: rectangle, ellipse, diamond, triangle, pentagon, hexagon, star, line, arrow, curve, elbow or unknown
// found.start, found.end: an open stroke's ends, in the bitmap's pixels
// found.head_at_start, found.head_at_end: which ends of an arrow, a curve or an elbow carry a head
// found.path: a curve's five points or an elbow's ends and corners, in the bitmap's pixels
// found.centre, found.width, found.height: a closed shape's centre and its size before it is turned
// found.rotation_degrees: how far a closed shape is turned clockwise about its centre
// found.fit: how well the ink matches the kind, 0 to 1

const auto corners = outline(Kind::star);  // a polygon kind's corners in the box from -1 to 1, y down
```

```cpp
const Tracing tracing = Tracer{}.trace({.width = width, .height = height, .bits = bits});
// tracing.strokes: each stroke's centre line, point by point in the bitmap's pixels, longest first
// tracing.strokes[i].closed: whether it comes back round to where it started (a circle, a box drawn in one go)
// tracing.stroke_width: the pen's width in pixels, 0 when there is no ink
```

`Recogniser`'s fields are its thresholds; the defaults suit strokes 2 to 6 px wide on drawings 50 to 600 px across. Anything it isn't sure of is `unknown`: a wrong shape is worse than ink shown as drawn.

## How it works

1. **Scale.** A bitmap over 200 px on its longer side is read in square cells (a cell is ink when any of its pixels is), which keeps a region to a few tens of milliseconds. Open strokes go back to the full pixels for steps 5 and 6.
2. **One drawing.** The ink is thickened by a disc (a chamfer distance transform) wide enough to bridge gaps of 10% of its mean side, so strokes that don't quite meet at a corner, or a shape that doesn't quite close, become one piece. A second piece holding more than a speck of ink (twice the stroke width squared) is writing or another drawing: `unknown`. The stroke width is twice the ink's area over its edge pixels.
3. **Closed or open.** Paper the thickened ink encloses is a hole. With no hole the ink is an open stroke. A second sizeable hole (a divided box, a figure eight, a star drawn as a pentagram) can only be a star: everything the paper around the ink doesn't reach, the strokes too, is fitted as in step 4, and anything but a star is `unknown`. Otherwise the hole is grown back over the paper to the ink, never across ink or into the paper around the shape, which gives the shape's inside, free of overshooting corners. An inside under a fifth of the ink's box (the middle of a pentagram) is tried as a crossed star, and is an open stroke otherwise.
4. **Closed shapes.** Each kind is fitted to the inside's turned bounding box and scored by intersection over union with the inside: a rectangle, an ellipse and a diamond for each turn from −10° to 10°, and a triangle, pentagon, hexagon and star for each turn through the angle that brings it back to itself (360°, 72°, 60° and 72°), every 3° (4° for the triangle) and then to the degree. Their outlines (`outline`) are an isosceles triangle with its apex up, a regular pentagon and star point up and a regular hexagon with a flat top, each stretched to the box, so a squashed one fits too. A triangle, pentagon or hexagon must score at least 0.8 and a star 0.7 (its narrow points lose most to the pen's width), and each must beat every other kind by 0.05, including a rectangle, ellipse or diamond turned any way, so a tilted box or ellipse is never read as a polygon. Otherwise the chosen kind must score at least 0.82, at least as well as every polygon, and a diamond or an ellipse must beat the other upright kinds by 0.08. Rectangles and ellipses are told apart by how much of the box's corners (each 0.3 of the sides) the inside fills: a rectangle fills at least 35% even when its sides bow, an ellipse at most 15%; a rounded square in between is `unknown`. Then no more than a speck of ink may lie well inside the fitted shape (writing in a box) or well outside it (something drawn on). The shape's centre, size and turn are reported in the bitmap's pixels, sized to the middle of its stroke.
5. **Straight strokes.** The two furthest-apart pixels, found on the convex hull, are the ends, and the shaft runs between them. The middle 40% of the stroke must stay within its width plus 2.5% of the length of the shaft; a stroke that strays is tried as a bent one (step 6), and ink off the shaft in the middle is `unknown`. Near each end, ink that leaves the shaft at more than about 12° is a barb. An end with no barbs is plain; an arrowhead has one barb on each side, each a short straight stroke from the end swept back between about 15° and 75°, the two about the same size. Anything else at an end, such as a hook, is `unknown`.
6. **Bent strokes.** The stroke's centre line is the longest stroke `Tracer` finds. A sharp hook back at an end, a barb the tracer carried on from the shaft, is cut off, and each end runs on as far as the ink does straight ahead. Ink more than the pen's width off the line must lie near an end, where it is read as an arrowhead as in step 5, measured from the line's direction there. An **elbow** is two or three straight legs (Douglas-Peucker corners, within the pen's width plus 3% of the length), each leaning no more than 15° off the bitmap's axes, at least three widths and 5% of the length long, and turning from across to down at each corner. A **curve** bends one way only, by 25° to 65° from end to end (from its sagitta), or up to 120° when it carries a head, and stays within half the pen's width plus 3% of its chord of the circle through its ends and its middle. An open arc bending further is `unknown`, since it can't be told from a shape left open.

## How tracing works

`Tracer` turns ink into pen strokes with no model. Its fields are its thresholds, in stroke widths, so the defaults suit any scale. A whole page of ink, about 1000 by 1600 px, traces in 10 to 20 ms.

1. **Pinholes.** Paper enclosed by ink and no bigger than a square the pen's width across is filled, so two strokes drawn side by side don't thin to a ladder of tiny loops.
2. **Thin.** The ink is thinned to lines one pixel wide (Zhang-Suen), and the L-shaped steps it leaves on diagonals are cut to diagonals. The stroke width is twice the median distance from the lines to the paper (a chamfer distance transform), and at least 2 px.
3. **Nodes and edges.** A line pixel without exactly two neighbours is an end or a junction. Junction pixels within a stroke width of each other, or within the ink's own width there where it is thicker (where lines cross), are one junction. The lines between nodes are edges; a line with no node at all is a loop (a clean circle). Loops shorter than a ring round a hole the pen's width across are dropped as knots.
4. **Spurs.** A branch shorter than 2.5 widths with a free end, the spur thinning leaves at a corner or a stroke's end, is pruned, shortest first, until none is left. A node left with two edges is a bend, not a junction, and its edges become one: a corner of a box stays in the box's outline.
5. **Good continuation.** At each junction the branch ends are paired, straightest pair first, never turning by more than 80°. The pairs are chained into strokes: open strokes start at ends with no partner, and what's left over are closed loops. An arrow drawn up to a circle crosses straight on through neither, so the circle and the shaft come out separate. Strokes under 2 widths are specks and are dropped.
6. **Gaps.** Two open strokes whose ends are within 8 widths and point at each other within 20° are joined, closest pair first; across a gap of a pixel or two an end may be off the other's line by up to the pen's width, since the angle means little there.
7. **Closed.** A loop is closed, and so is an open stroke at least 8 widths long with one end within 3 widths (or a tenth of its size, for a big shape whose corner doesn't quite meet) of its other third, so a circle whose end runs on past its start counts.

`inkcast debug` draws each frame's traced strokes into `NN-strokes.jpg`, each in its own colour with a dot where it starts.

## With the shape model

`sketch` doesn't use the shape model itself and stays standard C++ with no dependencies. The server's `LocalInterpreter` (`server/src/interpret/`) runs both on each drawing: `sketch` supplies position, size, ends and heads, and the shape CNN (`server/third_party/shape_cnn/`) supplies or checks the kind. Where `sketch` says `unknown` the model can supply a closed shape (the planner then takes the box from the ink) or an arrow (ends from `Tracer`'s longest stroke); where they disagree the drawing stays ink. `inkcast debug` shows each reader's answer, and `--no-shape-model` leaves `sketch` alone. The model fixed most of what this README lists under Limits for real photos: a lemon-shaped oval, circle 5 and faint or hooked arrows are read when `sketch` alone gave `unknown`.

## Limits

- A single straight stroke is a line even when it is the letter I or l; the caller decides whether the ink is big enough to be a drawing.
- Rectangles, ellipses and diamonds turned more than 10° are `unknown`, and a square turned 45° is a diamond. A turned triangle, pentagon, hexagon or star is read, but a lopsided one (a right-angled triangle, a pentagon with a long side) fits its outline less well and may be `unknown`. Only five-pointed stars are stars.
- A hexagon fits an ellipse nearly as well as its own outline, so a small or wobbly one is sometimes `unknown`.
- Arrowheads must be open barbs; closed or filled triangular heads usually come out `unknown`, and so do heads longer than about a third of a short arrow.
- A curve without a head bending more than 65° is `unknown`, and so is an S-bend, an elbow with three corners or with legs that don't run along the axes, and a connector whose legs were drawn as separate strokes that cross at a corner (the tracer splits them there). A thick pen's small arrowhead at the end of a curve or an elbow is sometimes too blurred to read, and the stroke is `unknown`.
- The tracer pairs branches by direction alone, so an arrowhead whose tip lies on a circle can carry a barb into the circle's outline and split it. A box whose stroke has a break next to a connector can take the connector into its outline. Small handwriting breaks into many short strokes.
