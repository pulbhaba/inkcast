# sketch

Recognises one hand-drawn rectangle, ellipse, diamond, straight line or arrow in a bitmap of pencil strokes. The server uses it to read simple shapes when there is no model to ask. It is standard C++20 with no dependencies (doctest only for its tests) and includes nothing from the server.

## API

```cpp
#include "sketch/sketch.hpp"

using namespace inkcast::sketch;

std::vector<std::uint8_t> bits = ...;  // width * height bytes, row by row; nonzero is ink
const Recognition found = Recogniser{}.recognise({.width = width, .height = height, .bits = bits});
// found.kind: rectangle, ellipse, diamond, line, arrow or unknown
// found.start, found.end: a line's or arrow's ends, in the bitmap's pixels
// found.head_at_start, found.head_at_end: which ends of an arrow carry a head
// found.fit: how well the ink matches the kind, 0 to 1
```

`Recogniser`'s fields are its thresholds; the defaults suit strokes 2 to 6 px wide on drawings 50 to 600 px across. Anything it isn't sure of is `unknown`: a wrong shape is worse than ink shown as drawn.

## How it works

1. **Scale.** A bitmap over 200 px on its longer side is read in square cells (a cell is ink when any of its pixels is), which keeps a region to a few milliseconds. Lines and arrows go back to the full pixels for step 5.
2. **One drawing.** The ink is thickened by a disc (a chamfer distance transform) wide enough to bridge gaps of 10% of its mean side, so strokes that don't quite meet at a corner, or a shape that doesn't quite close, become one piece. A second piece holding more than a speck of ink (twice the stroke width squared) is writing or another drawing: `unknown`. The stroke width is twice the ink's area over its edge pixels.
3. **Closed or open.** Paper the thickened ink encloses is a hole. With no hole the ink is an open stroke. A second sizeable hole (a divided box, a figure eight) is `unknown`. Otherwise the hole is grown back over the paper to the ink, never across ink or into the paper around the shape, which gives the shape's inside, free of overshooting corners. An inside under a fifth of the ink's box is an open stroke too.
4. **Closed shapes.** For each turn from −10° to 10°, a rectangle, an ellipse and a diamond are fitted to the inside's turned bounding box and scored by intersection over union with the inside. The chosen kind must score at least 0.82, and a diamond or an ellipse must beat the other kinds by 0.08. Rectangles and ellipses are told apart by how much of the box's corners (each 0.3 of the sides) the inside fills: a rectangle fills at least 35% even when its sides bow, an ellipse at most 15%; a rounded square in between is `unknown`. Then no more than a speck of ink may lie well inside the fitted shape (writing in a box) or well outside it (something drawn on).
5. **Open strokes.** The two furthest-apart pixels, found on the convex hull, are the ends, and the shaft runs between them. The middle 40% of the stroke must stay within its width plus 2.5% of the length of the shaft, which rules out curves, zigzags and handwriting; ink off the shaft in the middle is `unknown`. Near each end, ink that leaves the shaft at more than about 12° is a barb. An end with no barbs is plain; an arrowhead has one barb on each side, each a short straight stroke from the end swept back between about 15° and 75°, the two about the same size. Anything else at an end, such as a hook, is `unknown`.

## Limits

- A single straight stroke is a line even when it is the letter I or l; the caller decides whether the ink is big enough to be a drawing.
- Shapes turned more than 10° are `unknown`, and a square turned 45° is a diamond.
- Arrowheads must be open barbs; closed or filled triangular heads usually come out `unknown`, and so do heads longer than about a third of a short arrow.
- Curved and elbow connectors are `unknown`.
