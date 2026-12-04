# Protocol

The messages between the phone, the server and the browser. `examples/` holds one JSON file per message variant, plus `invalid/` ones that must be rejected; the server's C++ tests and the web's Vitest tests both parse them, so the two sides can't drift apart.

## Transport

Everything runs on the server's one port (8686 by default), over WebSockets on the same HTTP server that serves the viewer.

| Path | Who | Direction |
|---|---|---|
| `GET /` and the viewer's assets | browser | the embedded web viewer |
| `GET /health` | anyone | `ok` |
| `GET /frame.jpg` | browser | the last accepted page as a JPEG, in the page pixels that board boxes use; 404 until a frame is accepted |
| WebSocket `/phone` | phone | phone messages in, nothing out |
| WebSocket `/board` | browser | browser messages out, viewer messages in |

## Phone (`/phone`)

- **`hello`** (text message) comes first. Until pairing arrives in milestone 5 the server accepts any `pairingToken`; the apps send `"lan"`. Only one phone is connected at a time: a new hello replaces the old connection.
- **`heartbeat`** (text message) every 5 s. The server marks the phone disconnected after 15 s without one.
- **`frame`** (binary message): a 4-byte big-endian length `N`, then `N` bytes of the `frame` JSON header, then the JPEG of the flattened page, 1600 px on its long side. A binary message over 1 MiB is refused.

Until milestone 5 this is plain `ws://` with no authentication, so run the server with `--host 0.0.0.0` only on a network you trust.

## Browser (`/board`)

- On connect the server sends `initialState` with the whole board, then `status`.
- Each change to the board is a `patch` whose `revision` is the board's revision after it. A browser ignores a patch at or below the revision it has, and sends `requestState` when it sees a gap; the server answers with `initialState`.
- `status` is sent whenever the phone's state, the processing stage or the timings change; `warning` carries a message to show, such as a failed model call.
- **Viewer messages** (`examples/viewer-message/`) go from the browser to the server:
  - `requestState`: send `initialState` again.
  - `clear`: a new sheet of paper. The board empties and every browser gets `initialState`; the revision keeps counting up, so it never goes backwards. The next frame from the phone becomes the session's first frame again.

## Board objects and connections

The board (`initialState`, and the `createObject` and `createConnection` ops in a `patch`) is in the flattened page's pixels.

- A **shape** object's `kind` is `rectangle`, `ellipse`, `diamond`, `triangle`, `pentagon`, `hexagon` or `star`. Its `box` is the shape before it is turned, and the optional `rotation` turns it clockwise about the box's centre, in degrees; an upright shape leaves it out (or sends 0). A triangle, pentagon, hexagon or star fills its box the way `sketch::outline` lays it out: an isosceles triangle with its apex at the top middle and its base along the bottom, a regular pentagon and a regular five-pointed star point up, and a regular hexagon with a flat top and bottom, each stretched to fill the box. Rectangles, ellipses and diamonds are drawn upright.
- A **connection**'s `route` is `straight` (two points), `curved` (a smooth line through its points) or `elbow` (a line that turns a right angle at each point between its ends, its legs running across and down the page). A straight connection leaves `route` out, and a reader treats a missing `route` as straight.

## Model answers (`examples/ai-action/`)

The model, or the local reader, answers with actions that name regions of new ink and objects on the board, never coordinates: code decides where things are. `shape` names any of the shape kinds above, and `connection` names its `route` (`straight` when left out, though the model's JSON schema always asks for it). The planner works out the rest from the regions' ink: a turned triangle, pentagon, hexagon or star takes its box and rotation from fitting the region's ink, a curved connection follows the stroke as traced, and an elbow lays its legs across and down the page, as drawn when the ink reads as an elbow and joined to the middle of the sides its legs leave from.
