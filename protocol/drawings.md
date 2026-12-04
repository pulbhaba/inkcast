# Collected drawings

`inkcast --collect <dir>` (off by default) saves every region of new ink the server finds, so a person can label the drawings and we can train our own openly licensed shape model on them. **Only the drawings are saved: never a model's or the local reader's answer.** Nothing leaves the machine.

## Files

One folder per server run, named for when it started (local time), and three files per region:

```
<dir>/20261204-100432/
  0007-r12.json        the drawing (below)
  0007-r12.jpg         the page photo cut to photoBox
  0007-r12.png         the region's own ink, box-sized, 8-bit grey: 255 where the ink is, 0 elsewhere
  0007-r12.label.json  written later by the labelling page, when a person labels it
```

`0007` is the frame's sequence number from the phone (at least four digits; `inkcast debug` and `inkcast replay` use the photo's position, from 1), `r12` the region's number. A drawing is saved once the server has planned its frame; a frame the model gave no answer for is tried again with the next one, and its regions are saved then. A drawing's id is `<folder>/<name>`, such as `20261204-100432/0007-r12`. The drawing file is written once and never changed; a label is its own file.

## Drawing (`examples/drawing/drawing.json`)

| Field | Meaning |
|---|---|
| `format`, `version` | `"inkcast-drawing"`, `1` |
| `id` | as above |
| `savedAt` | UTC, ISO 8601, whole seconds |
| `page` | `width`, `height` of the flattened page, in pixels |
| `region` | the region's number in the session |
| `box` | the region's box on the page: `x`, `y`, `width`, `height` |
| `insideOf` | the number of the region whose closed shape encloses this one, or `null`. Geometry from the splitter, not a reading |
| `photo`, `photoBox` | the photo crop's file name, and its box on the page: `box` grown by 4 stroke widths, clipped to the page |
| `ink` | the ink mask's file name |
| `strokeWidth` | the pen's width in pixels, from the tracer |
| `strokes` | the traced strokes, as `sketch::Tracer` gives them: `closed`, and `points` as `[x, y]` pairs relative to `box`, rounded to 0.1 px |

A reader refuses a drawing with any other field, so no answer can ride along.

## Label (`examples/drawing/label.json`)

| Field | Meaning |
|---|---|
| `format`, `version` | `"inkcast-label"`, `1` |
| `drawing` | the drawing's id |
| `label` | one of the labels below |
| `labelledAt` | UTC, ISO 8601, whole seconds |
| `note` | optional free text, such as what the writing says |

Labels: `rectangle`, `ellipse`, `diamond`, `triangle`, `pentagon`, `hexagon`, `star`, `line`, `arrow`, `curved-connector`, `elbow-connector`, `writing`, `other` (a drawing of none of these kinds), `not-one-drawing` (the splitter cut a drawing apart or joined two).

## Labelling page

With `--collect`, the server also serves the viewer's labelling page at `/label` and these endpoints; without it they are 404. Like the rest of the server until milestone 5, they have no authentication.

| Request | Answer |
|---|---|
| `GET /api/drawings` | `{"drawings": [{"id": ..., "label": "ellipse" or null}, ...]}`, newest first |
| `GET /api/drawings/<folder>/<file>` | one of the drawing's files (`.json`, `.jpg`, `.png`, `.label.json`) |
| `PUT /api/drawings/<folder>/<name>/label` | body: a label; 204 when saved, 400 when it isn't a valid label for that drawing |

`<folder>` and `<file>` must match the names above exactly (no `/`, `..` or other characters), or the answer is 404.
