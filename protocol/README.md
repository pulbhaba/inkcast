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
