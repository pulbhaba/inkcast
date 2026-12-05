## Inkcast v1: live digital whiteboard from a phone camera over paper

Written 2026-12-03. First plan for a new open-source project: turn what someone draws on paper into a clean, live diagram in a browser they can share in a meeting.

Revised 2026-12-03: server moved from Node to C++. Revised again 2026-12-03: a home server on the user's tailnet as the hosted path, installable packages on macOS, Windows and Linux, and a Docker image. Revised again 2026-12-03 (evening): any model provider, an Android app, and the scope of version 1 (see Where it stands). Revised 2026-12-04: local recognition for version 2 (milestones 8 and 9), after testing the `desert-ant-labs/shapes` model. Updated 2026-12-04 (afternoon): milestones 8 and 9 built. Updated 2026-12-06: our own shape model released and built into the local reader.

- **Repo / branch:** `~/projects/inkcast`, `main`, public on GitHub (`pulbhaba/inkcast`).
- **Licence:** AGPL-3.0.
- **Status:** version 1.1.0 released 2026-12-04: drawings split on real pages, more shapes, `--collect` and `/label`, and capture apps that send a page soon after the pen lifts. Version 1.0.0 was released 2026-12-03, after the user tested the macOS package on a MacBook; v0.1.0 was a preview pre-release.

---

### Where it stands (2026-12-03)

- **Done:** milestones 1 to 4, the capture apps for iOS and Android (milestone 6, less the QR scanner), and most of milestone 7 (installers, Docker image, CI, the release job on `v*` tags).
- **First run against real models, 2026-12-03:** a hand-drawn page from an iPhone, read by OpenAI's `gpt-6-sol` and `gpt-6-luna`, came out as circles with their labels, a rectangle, text and arrows. The user found it working. `gpt-6-luna` is the cheapest model on the user's key and the one they use.
- **Version 1 ships without milestone 5.** Plain `ws://` on a trusted network, with no pairing, TLS or QR code, is how the user expects version 1 to work. Over a tailnet, `tailscale serve` adds HTTPS.
- **Version 2:** board snapshots in `~/.inkcast/sessions/`, the browser's camera view of the last frame, the web favicon, milestone 5, and better reading without a model (milestones 8 and 9, see Version 2: local recognition).
- **Version 1.0.0:** the user tested the macOS package on a MacBook and released it on 2026-12-03.
- **Milestones 8 and 9 built, released in 1.1.0 on 2026-12-04:** strokes recovered from ink, ink split into drawings with an "inside of" link, triangles, pentagons, hexagons, stars and curved or elbow connectors, `--collect` and a labelling page. Results and limits are under Version 2: local recognition.

---

### What and why

Explaining an idea on a call is slow when you have to draw it with a mouse. With Inkcast, a phone mounted over the desk watches the paper. A rough circle with "DB" scrawled in it appears in the browser as a clean circle with the typed text "DB", and an arrow drawn between two boxes becomes a clean arrow joining them. The person shares the browser tab in Teams or Zoom and keeps drawing with a pen, without touching the phone or the computer.

- **In scope:** the iOS capture app, the server (the laptop runs one command, or a home server on the user's Tailscale tailnet runs the Docker image), and the browser viewer. Installers for macOS, Windows and Linux, and a multi-arch Docker image. Shape and text recognition, connections, live updates, export to SVG, PNG and JSON, fullscreen, and pairing by QR code on the same Wi-Fi.
- **Also built for v1** (added 2026-12-03): a native Android capture app, and model providers besides Claude (OpenAI, Gemini, OpenRouter, Ollama, any OpenAI-compatible server).
- **Out of scope for v1** (see Future concerns): editing in the browser, MCP, a hosted multi-user service, a moving camera, erasing and crossing out, more than one page per session. Pairing and TLS (milestone 5), board snapshots and the camera view move to version 2.

---

### How

Three parts, and one process to run on the laptop:

- **iOS app (Swift).** Locks the camera, finds the page and flattens it, waits until no hand is in view and the page has stopped changing, then sends the flattened page.
- **Server (C++20, one `inkcast` executable per OS).** Finds the new ink, asks a vision model what it is, turns the answer into board changes, keeps the board, and pushes changes to browsers. It serves the browser app too, and holds the API key. Boost.Beast/Asio with OpenSSL runs the HTTP server, the WSS server and the HTTPS client for the Claude Messages API. There is no official C++ SDK, so it calls the REST API directly. JSON goes through nlohmann/json. CMake and vcpkg (manifest mode, static triplets) build it, and GitHub Actions builds it for macOS, Windows and Linux.
- **Web viewer (React + Vite + Excalidraw, TypeScript, read-only).** Draws the board and exports it. CMake turns the built `web/dist` into a generated source file, so the assets are embedded in the server binary and a release is one executable.

- **Packaging.** CPack builds the installers from the server's CMake project: a `.pkg` on macOS (`/usr/local/bin/inkcast`), a `.deb` and an `.rpm` on Linux (`/usr/bin/inkcast`), an `.msi` on Windows (adds its `bin` folder to the PATH), plus `.tar.gz` or `.zip` archives. They only put the CLI on the PATH; nothing runs as a service. The `Dockerfile` at the repo root builds the web viewer and the server, and the final image is `debian:trixie-slim` with a non-root user, port 8686, and a `/data` volume as `HOME`, so `~/.inkcast` survives the container. `inkcast --host <ip>` sets the listen address; the default stays `127.0.0.1`, and the image passes `0.0.0.0`.

Repo layout: `server/` (CMake project), `web/` (pnpm + Vite project), `apps/ios/`, `protocol/examples/`, and the `Dockerfile` with `docker-compose.example.yml`. There is no root pnpm workspace.

The protocol contract has two sides. On the server it is C++ structs and `std::variant` unions, parsed and validated with nlohmann/json. The web has hand-written TypeScript types for `BrowserMessage`. Example JSON messages in `protocol/examples/` are parsed by both the C++ tests and a web Vitest test, so drift fails a test. There is no code generator.

Code decides **where** things are; the model decides **what** they are. The server finds the ink regions and draws a numbered box around each one on the image it sends, and the model answers in terms of those numbers ("region 4 is a rectangle with the text 'API Gateway'; region 7 is an arrow from 4 to 2"). The model is never asked for coordinates, which keeps shapes from jittering or being duplicated, and it can only describe ink that is actually on the page.

```mermaid
classDiagram
  namespace Protocol {
    class PhoneMessage {
      <<union>>
      hello(pairingToken: string)
      frame(seq: number, capturedAt: number, jpeg: bytes)
      heartbeat(sentAt: number)
    }
    class BrowserMessage {
      <<union>>
      initialState(board: Board)
      patch(revision: number, ops: BoardOp[])
      status(phone: PhoneState, stage: Stage, timings: Timings)
      warning(message: string)
    }
    class BoardOp {
      <<union>>
      createObject(object: BoardObject)
      updateObject(id: string, changes: BoardObjectChanges)
      createConnection(connection: Connection)
    }
    class BoardObject {
      +id: string
      +kind: rectangle | ellipse | diamond | text | ink
      +box: Box
      +text: string | null
      +regionIds: string[]
      +lowConfidence: boolean
    }
    class Connection {
      +id: string
      +kind: arrow | line
      +from: string | null
      +to: string | null
      +points: Point[]
    }
  }
  namespace Server {
    class SessionHub {
      <<service>>
      +onPhoneMessage(msg: PhoneMessage) void
      +onBrowserConnect(socket: BrowserSocket) void
    }
    class LatestFrameSlot {
      +put(frame: Frame) void
      +take() optional~Frame~
    }
    class InkExtractor {
      <<pure>>
      +extract(jpeg: Bytes) InkMask
    }
    class RegionDiff {
      <<pure>>
      +newRegions(previous: InkMask, current: InkMask, known: Region[]) RegionChange
    }
    class MarkedImage {
      <<pure>>
      +render(jpeg: Bytes, regions: Region[]) Bytes
    }
    class VisionInterpreter {
      <<interface>>
      +interpret(input: InterpretInput) AiAction[]
    }
    class ClaudeInterpreter {
      +interpret(input: InterpretInput) AiAction[]
    }
    class ActionPlanner {
      <<pure>>
      +plan(actions: AiAction[], regions: Region[], board: Board) BoardOp[]
    }
    class BoardStore {
      +current() Board
      +apply(ops: BoardOp[]) Patch
      +reset() Board
    }
  }
  namespace Web {
    class BoardView {
      +board: Board
      +onPatch(patch: Patch) void
    }
    class SceneMapper {
      <<pure>>
      +toElements(board: Board) ExcalidrawElement[]
    }
  }
  namespace iOS {
    class CaptureController {
      +lockCamera() void
      +setPageCorners(corners: Quad) void
    }
    class StabilityGate {
      <<pure>>
      +decide(previous: Thumb, current: Thumb, handVisible: Bool) GateResult
    }
    class FrameUploader {
      +send(frame: Frame) void
      +state: ConnectionState
    }
  }
  CaptureController --> StabilityGate : each tick
  CaptureController --> FrameUploader : stable and changed
  FrameUploader ..> PhoneMessage : sends
  SessionHub --> LatestFrameSlot : newest frame wins
  SessionHub --> InkExtractor
  SessionHub --> RegionDiff
  SessionHub --> MarkedImage
  SessionHub --> VisionInterpreter : only when new ink
  ClaudeInterpreter ..|> VisionInterpreter
  SessionHub --> ActionPlanner : validates AiAction
  SessionHub --> BoardStore
  SessionHub ..> BrowserMessage : broadcasts
  BoardStore *-- BoardObject
  BoardStore *-- Connection
  BoardView --> SceneMapper
```

- **Frame pipeline on the phone.** Focus, exposure and white balance are locked when capture starts. Page corners come from Vision's document detection, and the user can drag them. Each tick (1, 2 or 3 s, default 2) the phone flattens the page with `CIPerspectiveCorrection` and makes a small grey thumbnail. `StabilityGate` sends only when no hand is visible (`VNDetectHumanHandPoseRequest`), the page matches the previous tick (so the pen has lifted) and it differs from the last frame sent. Frames go out as one binary WebSocket message: a JSON header followed by a JPEG at 1600 px on the long side, quality about 0.7 (roughly 150–300 KB).
- **Frame pipeline on the server.** stb_image decodes the JPEG, and stb_image_write encodes the marked image, which keeps the build free of OpenCV. Ink thresholding, connected regions and box drawing are our own small pure functions. `InkExtractor` thresholds the ink, and `RegionDiff` compares it with the last accepted mask and groups the new ink into connected regions. If there's less new ink than the threshold, the frame stops there and costs nothing. Otherwise `MarkedImage` draws numbered boxes on a 1200 px copy, and the interpreter gets that image, the new region list and the board as JSON.
- **The model's answer** is parsed into the C++ `AiAction` types and validated with nlohmann/json, with Claude structured outputs on top. `ActionPlanner` rejects any action that names an unknown region or object. It turns geometry into perfect shapes: a box from the region's bounds, an ellipse fitted to them, an arrow's ends snapped to the nearest object edges. Text written inside an existing shape updates that shape instead of creating a new one. Ink the model isn't sure about becomes an `ink` object that shows the original cropped pixels with a "check this" outline, never a guess.
- **Revisions.** Every patch increments the board revision. A browser that connects or reconnects gets the full board, which is small. A browser that sees a gap in revisions asks for the full board again. Ignoring patches at or below its current revision makes replays harmless.
- **Queue.** Each session has one frame slot, and a newer frame replaces an older one waiting there, so the server never works through a backlog of old frames. One model call runs per session at a time.
- **Storage.** The board is kept in memory, with a JSON snapshot in `~/.inkcast/sessions/` after each patch. The last accepted frame is kept for the browser's "camera view" panel.
- **Pairing and security.** On first run the server creates a self-signed certificate in `~/.inkcast/`. The browser opens on `http://localhost`, which only the laptop can reach, and shows a QR code with `wss://<LAN IP>:<port>`, a one-time pairing token (valid 5 minutes) and the certificate's SHA-256 fingerprint. The phone pins that fingerprint, which is why the self-signed certificate is safe, and swaps the token for a session token valid for one hour, renewed over the socket. Frames are limited to 1 MB and 1 per second per session, and anything without a valid session token is refused. The API key is read from the `ANTHROPIC_API_KEY` environment variable and never leaves the server. OpenSSL also generates the self-signed certificate.
- **Tailnet mode (home server).** The server runs in Docker on a home server, with its port published on the host's localhost only. `tailscale serve` sits in front: it ends TLS with a real `*.ts.net` certificate and passes the tailnet identity in its `Tailscale-User-*` headers. The phone (with the Tailscale app) connects to `wss://<machine>.<tailnet>.ts.net`, so it needs no fingerprint pinning, and tailnet membership is the pairing gate. The QR code then carries that URL and the token, without a fingerprint. On a home server the "only localhost sees the QR page" gate no longer holds, because the browser is on another machine. So the QR page is reachable only through the tailnet: the port is never published beyond the host's localhost, and the server answers the QR page only to requests that carry the tailnet identity. The laptop and LAN path with the self-signed certificate stays as it is.

```mermaid
flowchart LR
  phone[iPhone with Tailscale] -->|wss, ts.net certificate| serve[tailscale serve on the home server]
  browser[Browser on a tailnet device] -->|https| serve
  serve -->|http to 127.0.0.1:8686, Tailscale-User headers| container[inkcast container]
  container --> data[(/data volume)]
  container -->|HTTPS| claude[Claude Messages API]
```
- **Timings.** Capture to server is the phone's `capturedAt` corrected by a clock offset measured with heartbeats; image processing and the AI call are timed on the server. All three show in the browser's status panel and are logged per frame.

---

### Steps

Each milestone ends with something that runs. Tests go in the same commit as the code. Tests are minimum viable: a few per pure component and one end-to-end server test.

1. **Scaffold.** Repo layout (`server/`, `web/`, `apps/ios/`, `protocol/examples/`). A CMake + vcpkg server skeleton that builds and serves a health endpoint. A web skeleton. AGPL-3.0 `LICENSE` and README. A GitHub Actions matrix on ubuntu, macos and windows that builds the web, then the server, then runs the tests. Example files in `protocol/examples/` for `PhoneMessage`, `BrowserMessage`, `BoardOp` and `AiAction`, with minimal C++ parse tests.
2. **Ink and regions offline.** `InkExtractor`, `RegionDiff` and `MarkedImage` on stb_image, plus an `inkcast debug <photo...>` command that writes the marked images. A few tests use fixture photo sequences in `fixtures/` (clean page, one shape added, a lighting change).
3. **Interpreter and planner.** `VisionInterpreter`, `ClaudeInterpreter` (HTTPS client on Beast) and `ActionPlanner`. A few unit tests use recorded model answers and need no API calls. A replay command runs a fixture sequence through the real model and prints the board, which becomes the eval used to choose the default model (see Cost).
4. **Live board in the browser.** `BoardStore`, `SessionHub`, the browser WebSocket, `BoardView` and `SceneMapper`, plus status, clear, export and fullscreen. A `fake-phone` tool sends fixture frames over the phone protocol, so the whole thing can be demonstrated before the iOS app exists. It is a small C++ target in the server's CMake project: it reuses the protocol types and Beast, and the end-to-end test needs that client anyway. One end-to-end test: fake phone, server and a WebSocket client checking patches and revisions. A web Vitest test parses the shared examples.
5. **Pairing and TLS.** Certificate generation with OpenSSL, the QR code, token exchange, limits. The tailnet mode: behind `tailscale serve`, the QR has the `ts.net` URL and no fingerprint, and the QR page needs the tailnet identity headers. Two tests: a missing token is refused, and an oversized frame is refused.
6. **iOS app.** `CaptureController`, page corners, `StabilityGate`, `FrameUploader` with reconnect and backoff, the QR scanner, and the screens (preview, start and pause, interval, connection state, session ID, frame count, errors). XCTest for `StabilityGate` and the message encoding.
7. **Release.** Timings panel, the installers, the Docker image and the release workflow. Scaffolding done 2026-12-03: CPack builds the `.pkg`, `.msi`, `.deb`, `.rpm` and archives, the `Dockerfile` and compose example, `--host`, and CI that builds the installers (Linux arm64 included) and the image for amd64 and arm64, pushing it to GHCR on `v*` tags. Still to do: a release job on `v*` tags that uploads the installers to GitHub Releases, checking each installer on a clean machine, and a README with the mount setup and a short demo GIF.

8. **Splitting ink into drawings** (version 2). The first step towards reading pages without a model, and it helps the model too, since it names regions. See Version 2: local recognition.
9. **More shapes in `sketch`, and drawings for our own model** (version 2). Triangles, pentagons, hexagons and stars fitted the way rectangles and ellipses are now, curved or elbow connectors, and an opt-in collection of traced drawings to train our own shape model on. See Version 2: local recognition.

---

### Version 2: local recognition

Added 2026-12-04. Without a model, the server reads only lone rectangles, ellipses, diamonds, lines and arrows with `sketch`, and writing stays as ink. The aim is a useful free, offline mode, with the general model optional for pages the local tools can't read.

**What a test on 2026-12-04 showed.** The `desert-ant-labs/shapes` model (about 1–2 MB, 17 kinds) was run on a real Android page (a notebook page with circles, a ringed "1" and "2", arrows and a box). It reads pen strokes, not pictures, so the ink was traced first: a closed shape as its outer contour, an open stroke by thinning it to a line. Closed shapes came out well: the box at 0.99, the circles and ellipses at 0.89 to 0.99, even with writing or a ring inside; one small ring read as a hexagon. Arrows were weak: one of three read with confidence. When the page was split into pieces automatically, an arrow merged with the circle it touches and a faint arrow shaft broke in two, so most pieces came back "not a shape". **Splitting the page into drawings is the bottleneck for any reader, local or model.** The model itself can't be used (see Decisions).

**Milestone 8: splitting ink into drawings.** `RegionDiff` groups new ink by connected pixels and joins letter-sized fragments into words. It also needs to:

- **Split a closed shape from the strokes touching it.** Fill the paper the shape encloses, as `sketch` already does. The outline is the ink within a stroke width of that filled inside, and ink leaving it (an arrow, a connector) becomes its own region. This also closes the future concern about arrows drawn before capture starts.
- **Join a broken stroke.** Two fragments whose ends point at each other across a small gap (a few stroke widths, directions within about 20°) are one stroke, as with a faint arrow shaft. This is separate from letter grouping, which joins by box distance.
- **Keep what's inside a shape apart from it.** Writing or a ring inside a closed shape is its own region, marked as inside that shape, so the planner can make it the shape's label without asking.
- **Recover the strokes.** A test on 2026-12-04 recovered 11 of the 12 strokes in the diagram on the Oukitel page, with no model: thin the ink to lines, merge the pixels where lines meet into one junction, prune the short spurs thinning leaves, and at each junction continue through the two straightest branches. Each circle, the box and each arrow shaft came out as one stroke, an arrow was cut free of the circle it touches, and a faint broken shaft was joined across its gap. The misses: an arrowhead tangled with both its shaft and a circle split into its two barbs, and small handwriting broke into pieces. The strokes give the splitting above, and they are what milestone 9 collects. The test was one page; try more before building on it, especially arrows that end exactly on an outline.
- **Be measured on real pages.** Add real phone pages to `fixtures/` with the expected regions written down (one box per drawing), and a test that counts how many regions match. The Android page above is the first; more from the iPhone.

**Milestone 9: more shapes in `sketch`.** Closed shapes are fitted to their filled inside and scored by overlap, which the test showed is the reliable way to read photographed ink. Add triangles, pentagons, hexagons and stars as more fitted outlines, and curved and elbow connectors as open strokes. Same rule as now: anything unsure stays as ink. Each new kind needs an Excalidraw mapping in `SceneMapper`; kinds Excalidraw lacks (a star, a hexagon) become line shapes.

**Drawings for our own model** (added 2026-12-04). The test showed a small stroke model reads closed shapes well. We can't use that one, but we can train our own, openly licensed, if we have the drawings:

- **Collect.** `inkcast --collect <dir>`, off by default, saves each region of new ink as its crop and its traced strokes as JSON. Only the drawings: no model's or reader's answer is saved with them, so no model's output goes into the training data. Nothing leaves the machine; sending drawings in is up to the person.
- **Labels.** A person labels the collected drawings, with a small labelling page that shows each crop and its strokes. Model outputs aren't used as labels, and in particular never the `desert-ant-labs/shapes` model's: its terms forbid using its outputs to train a competing model or to assemble a competing dataset, and that clause outlasts the licence.
- **More drawings.** `sketch`'s own test generator makes synthetic drawings. Public sets such as Quick, Draw! and DIDI may help, once their licences are checked.
- **Training** comes after enough is collected, as its own milestone: a small model on the traced strokes, small enough to run in the server without a heavy runtime, published under an open licence with its data. Its size, runtime and how much data is enough are open questions.

**Built, 2026-12-04.** The contract came first (`Stroke`, `Tracing` and `Tracer` in `sketch.hpp`, a region's own `ink` mask and `inside_of`, the drawing format in `protocol/drawings.md`), then four pieces, each built and reviewed on its own:

- **Stroke recovery** (`sketch::Tracer`, standard C++): thinning, junctions, spur pruning, continuation through the straightest branches, gap bridging. 11–26 ms a page. `inkcast debug` writes the strokes.
- **Splitting** (`server/src/ink/drawing_split.cpp`, called by `RegionDiff`): closed shapes keep their outline, strokes leaving them are regions of their own, broken shafts and cut-off barbs rejoin, and what's inside a shape is its own region marked `inside_of`. It adds about 130 ms a frame.
- **More shapes:** triangles, pentagons, hexagons and stars at any turn (`rotation` on the board), curved and elbow connectors (`route` on connections), drawn by the viewer as turned lines and multi-point arrows.
- **Collecting:** `--collect <dir>` on `run`, `debug` and `replay` saves each drawing's photo crop, ink mask and strokes, with no answer; `/label` shows them for a person to label.

**Measured on real pages.** Six fixture frames in `fixtures/real/` (four from the Oukitel, two from the iPhone, one under warm light) with the expected drawings written by hand in `expected.json`:

| Page | Drawings matched before | After | "Inside of" right |
|---|---|---|---|
| Oukitel page 1 | 7/9 | 9/9 | 2/2 |
| Oukitel page 2, ring added | 1/1 | 1/1 | 1/1 |
| Oukitel page 3, more added | 3/4 | 4/4 | 2/2 |
| Oukitel page 4, full page | 11/14 | 14/14 | 5/5 |
| iPhone page 4 | 10/14 | 14/14 | 5/5 |
| iPhone page 4, warm light | 5/14 | 8/14 | 0/5 |

An iPhone frame that isn't a fixture split into all 15 of its drawings. With `gpt-6-astra` on 8687, the Oukitel's full page came out right: all ten shapes, each ringed number as a small circle with its digit inside the bigger one, "NOTES" as text, and all four arrows joined at both ends.

**Limits found.** Splitting is no longer the bottleneck:

- **Ink extraction** loses faint ink under warm light, which breaks circles up, and lets the page's printed grey "NOTES" through.
- **`sketch` on real ink** reads few of the hand-drawn shapes: on the full iPhone page two circles, the box and two arrows, but not the lemon-shaped oval, circle 5 or a half-faint arrow. Under warm light it drew a false elbow line from broken ink.
- **Small specks** along the page edge still become regions.

**Our shape model, built in 2026-12-06.** The model trained from the drawings Inkcast collects was released as [shape-recognition](https://github.com/pulbhaba/shape-recognition) v0.1 (MIT; a small CNN, 12 classes that are our drawing labels, trained on generated drawings, 88% on 50 real drawings). It is vendored in `server/third_party/shape_cnn/` (header and 1.9 MB of weights, embedded in the binary at build time) and `LocalInterpreter` uses it by default: `sketch` still gives the geometry, the model gives or checks the kind. Rule: under 60% confidence, `sketch` alone; model and `sketch` agree, that kind; `sketch` read nothing and the model is at least 80% sure of a closed shape or an arrow, the model's kind (an arrow's ends from the longest traced stroke, its head at the end with clearly more ink); a different kind, or writing, over `sketch`'s: ink as drawn. `--no-shape-model` turns it off. The C++ framing was checked bit for bit against Python (350 drawings, logits within 3e-6), and `shape_model_test.cpp` checks fixed masks. On the six fixture pages, drawings read as expected went from 30 of 56 to 44 (clean pages: oukitel page 1 4 to 8 of 9, page 4 9 to 13 of 14, iphone page 4 10 to 13 of 14, page 3 3 to 4 of 4); no drawing is read wrongly that wasn't before, and the warm-light page stays at 3 to 5 of 14 because its ink is broken before either reader sees it. A frame of 15 drawings takes about 0.7 s longer.

**Next:** better ink extraction (adaptive to the paper's colour, dropping printed grey), collecting and labelling drawings from real sessions, then deciding whether to fit `sketch` better or train our own model on them.

**Still open:** reading writing without a model. That needs an openly licensed handwriting recogniser small enough to bundle (see Open questions).

---

### Estimate

| Milestone | Size | Days |
|---|---|---|
| 1 Scaffold | M | 3 |
| 2 Ink and regions | M | 3–4 |
| 3 Interpreter and planner, eval | L | 4–5 |
| 4 Live board | M | 4–5 |
| 5 Pairing and TLS, tailnet mode | M | 3–4 |
| 6 iOS app | L | 4–5 |
| 7 Release: installers, image, release workflow | M | 2–3 |
| **Total** | | 23–29 |
| 8 Splitting ink into drawings (v2) | M | 3–4 |
| 9 More shapes in `sketch`, collecting drawings (v2) | M | 3–4 |

Milestone 3 is the riskiest and the one most likely to grow: getting recognition right on messy real drawings. C++ adds time to milestones 1, 2, 4 and 5: the CMake, vcpkg and three-OS CI setup, our own image functions in place of `sharp`, and Beast for WebSocket and TLS.

---

### Decisions

| Decision | Options considered | Chosen and why | Who, when |
|---|---|---|---|
| Number of components | Phone, server, web and MCP server as four parts; phone, server and web | **Phone + one server executable with the web app embedded**: one command to run, nothing to host | user, 2026-12-03 |
| Server language | Node + TypeScript; C++ | **C++20**: easier to package as one binary, and faster | user, 2026-12-03 |
| Build system and dependencies | CMake with vendored sources; CMake + Conan; CMake + vcpkg | **CMake + vcpkg in manifest mode, static triplets**, built by one GitHub Actions matrix (ubuntu, macos, windows) | user, 2026-12-03 (C++ and the three OSes); proposed (tooling) |
| Networking library | cpp-httplib plus a separate WebSocket library; Boost.Beast/Asio + OpenSSL | **Boost.Beast/Asio + OpenSSL**: one library for HTTP, WSS and the HTTPS client to the Claude API (no official C++ SDK) | proposed |
| Image library | OpenCV; stb_image and stb_image_write with our own functions | **stb + our own small pure functions** for thresholding, connected regions and boxes: no OpenCV | proposed |
| Test framework and scope | GoogleTest; Catch2; doctest. Broad suites with Playwright and many security cases; minimum viable | **doctest, minimum viable**: a few tests per pure component, one end-to-end server test, two security tests (missing token, oversized frame); no Playwright | user, 2026-12-03 (scope); proposed (doctest) |
| Distribution | `npx inkcast`; binaries on GitHub Releases | **GitHub Releases**, web assets embedded: installers and archives per OS (see Packages), and the Docker image on GHCR | proposed |
| Protocol contract | Shared JSON Schema with a code generator; C++ types plus hand-written TS types checked against shared examples | **C++ types + hand-written TS types**, both tested against `protocol/examples/`; no generator | proposed |
| MCP | Separate server; endpoint on the server; none | **None in v1**: the product is drawing to screen, and nothing needs an AI client to read the board yet | user, 2026-12-03 |
| Where it runs | Hosted service; on the user's laptop | **Laptop, same Wi-Fi**: the key and the drawings stay with the user, no accounts. Widened by Hosting below | user, 2026-12-03 |
| Hosting | Laptop; AWS Lambda; a home server on a tailnet | **Laptop, or a home server on the user's tailnet** (Tailscale free plan). Lambda would need API Gateway WebSockets, DynamoDB, S3 and SQS FIFO for state the server keeps in memory | user, 2026-12-03 |
| Packages | Bare binaries; installable packages | **.pkg, .msi, .deb and .rpm**, plus archives | user, 2026-12-03 |
| Docker | None; a single-arch image; a multi-arch image | **A multi-arch image** (linux/amd64 and linux/arm64) to add straight to the home server | user, 2026-12-03 |
| Package tooling | Per-OS scripts (pkgbuild, WiX, fpm); CPack | **CPack**: one config in the CMake project builds every format | proposed |
| Image registry | Docker Hub; GHCR | **GHCR, pushed on `v*` tags** only; other runs build without pushing | proposed |
| arm64 builds | QEMU emulation; native runners | **Native GitHub arm runners** (`ubuntu-24.04-arm`), not QEMU: emulated vcpkg and Boost builds take many times longer | proposed |
| Package signing | Signed and notarised; unsigned | **Unsigned in v1** (see Future concerns) | proposed |
| Windows installer toolset | WiX 3 via Chocolatey; WiX .NET tool v4+ | **WiX 5.0.2 .NET tool** (CPack's `CPACK_WIX_VERSION 4` mode): installs in seconds with `dotnet tool`, and later WiX releases need the Open Source Maintenance Fee EULA | proposed |
| Phone platform | Native iOS; a capture page in the phone's browser | **Native iOS first**: camera locking, Vision, and certificate pinning from the QR | user, 2026-12-03 |
| Where image processing runs | OpenCV on the server; page flattening on the phone and the ink diff on the server | **Phone + server without OpenCV** (stb on the server since the C++ move): no OpenCV build to fight | user, 2026-12-03 |
| Coordinates | From the model; from code, with the model naming numbered regions | **Code**: models place things poorly, regions stop invented shapes | user, 2026-12-03 |
| Canvas | tldraw; Excalidraw | **Excalidraw (MIT)**: tldraw needs a licence key in production | user, 2026-12-03 |
| Editing | Editable board with undo and redo; read-only | **Read-only in v1**, so undo and redo are dropped too | user, 2026-12-03 |
| Board operations | The spec's nine ops; create object, update object, create connection | **Three**: geometry comes from code, so move and resize are updates, and delete only happens through Clear until erasing is supported | proposed |
| Licence | MIT; GPL-3.0; AGPL-3.0 | **AGPL-3.0**: a hosted, modified copy must publish its source. No open licence forbids selling | user, 2026-12-03 |
| Default model | Opus 5.5, Sonnet 5.5, Haiku 5.5 | **Haiku 5.5**: labelling numbered regions is simple work; the milestone 3 eval confirms it, and the model stays configurable | user, 2026-12-03 |
| iOS distribution | TestFlight/App Store (US$99 a year); build from source with a free Apple ID | **Free Apple ID for v1**: people build it in Xcode; the app needs re-installing every 7 days | user, 2026-12-03 |
| Local before hosted | Hosted first; local first | **Local first**: anyone can run the server on their own machine; hosting comes later on the same server code | user, 2026-12-03 |
| Model providers | Claude only; one adapter per provider; Claude plus one OpenAI-compatible adapter | **Any provider**: an Anthropic adapter and an OpenAI Chat Completions adapter, which also covers Gemini, OpenRouter, Ollama, LM Studio and vLLM. `--provider`, `--model` and `--base-url` choose one; a new API family is one more `ModelApi` | user, 2026-12-03 |
| Model for the user's sessions | Claude Haiku 5.5; `gpt-6-sol`; `gpt-6-luna` | **`gpt-6-luna`**: the cheapest model on the user's OpenAI key, and it read their test page well. `gpt-6-sol` is the step up: on the fixtures it put a label into its box, where luna drew a second box | user, 2026-12-03 |
| Model for the user's sessions, revised | `gpt-6-luna`, `gpt-6-sol`, `gpt-6-astra`, all at effort low | **`gpt-6-astra`**: on the full Oukitel page it read every shape, both words and all four arrows in about 5 s; luna took 9–12 s and missed an arrow, sol answered in about 5 s | user, 2026-12-04 |
| Android | Out of scope; capture page in the browser; native app | **Native Kotlin app** (CameraX, MediaPipe hands), Android 9 and later | user, 2026-12-03 |
| Pairing and TLS in v1 | Milestone 5 before v1; plain `ws://` on a trusted network | **Plain `ws://` in v1**; milestone 5 moves to version 2 | user, 2026-12-03 |
| Snapshots, camera view, favicon | In v1; in v2 | **Version 2** | user, 2026-12-03 |
| Shape recognition without a model | `desert-ant-labs/shapes`; grow `sketch` | **Grow `sketch`**. The shapes model read closed shapes well, but its licence (Desert Ant Labs Source-Available 1.2) allows loading it only through their SDK (Swift, Kotlin, JavaScript; not C++), production use needs an API key per developer account and an online licence check with no opt-out, offline use needs a custom agreement, and it says it isn't open source. That doesn't fit a self-hosted AGPL server | user, 2026-12-04 |
| Order of the local recognition work | More shapes first; splitting ink into drawings first | **Splitting first**: on a real page it decided more than the shape reader did, and it helps the model too | user, 2026-12-04 |
| Our own shape model, released | Keep `sketch` only; bundle the released model | **Bundled and on by default in the local reader** (2026-12-06). shape-recognition v0.1 is MIT, which AGPL-3.0 can include, so the model, its header and weights ship in the source and binary with the MIT notice kept in `server/third_party/shape_cnn/LICENSE`. No licence check or key, unlike `desert-ant-labs/shapes`; its training data is generated by code and labelled by a person, never another model's output. Combination rule above; `--no-shape-model` to compare | user brief, 2026-12-06 |
| Our own shape model | None; train one on drawings Inkcast collects | **Collect drawings in milestone 9, train later**: an openly licensed model in place of the one we can't use. Only drawings are collected, labelled by a person; no model's output is used to train it | user, 2026-12-04 |

---

### Blockers

None to start. Milestone 6 needs an iPhone and Xcode, and the stand for the phone.

---

### Acceptance and tests

- **Acceptance:** with the phone over an A4 sheet, drawing two boxes with labels and an arrow between them shows two clean rectangles with typed labels and a clean arrow within about 5 s of lifting the pen. Writing more text in a box updates that box and creates nothing new. A hand over the page changes nothing. Reloading the browser shows the same board. Exports open correctly.
- **Automated:** `ctest` in `server/` (protocol examples, ink, regions, planner, store, two security tests, one end-to-end test with the fake phone), `pnpm test` in `web/` (Vitest on the protocol examples and `SceneMapper`), XCTest in `apps/ios`. CI runs the first two on all three OSes and never calls the model; recorded answers stand in.
- **Manual:** the fixture eval against the real model (milestone 3), and a session on a real iPhone over paper with a call shared in Teams (milestone 6).

---

### Cost

No infrastructure. The running cost is the user's own model API usage. One call is about 3k input tokens (two images plus the board) and a few hundred output tokens. At about one call every 6 s while drawing:

- **Opus 5.5:** about $0.02 a call, $10–15 an hour of drawing.
- **Sonnet 5.5:** about $0.01 a call, around $5 an hour.
- **Haiku 5.5:** about $0.0006 a call, around $0.05 an hour.

Default: Haiku 5.5 (decided 2026-12-03); the eval confirms it, and Sonnet 5.5 is the step up if it falls short. Skipping frames with no new ink cuts the cost further.

**CI minutes:** GitHub Actions is free for public repos. For a private repo, macOS runner minutes count 10 times Linux minutes (Windows 2 times), so a three-OS matrix on every push would use up the free 2,000 minutes a month quickly. Recommendation: make the repo public before turning on the matrix, or until then run macOS and Windows only on tags and on `main`.

**Home server and images:** no infrastructure cost. The Tailscale free plan covers a personal tailnet, and GHCR is free for public images. Native arm64 Linux runners are free for public repos but billed per minute on a private one, like macOS: another reason to make the repo public before the matrix runs regularly. The Docker job keeps the vcpkg dependencies in their own cached layer, so a server change doesn't rebuild Boost.

**iOS distribution:** TestFlight or the App Store needs an Apple Developer account, US$99 a year. Without one, people can build from source with a free Apple ID, but the app then stops working after 7 days. Decided 2026-12-03: v1 is built from source with free Apple IDs; pay for the account once people are using it.

---

### Future concerns

- **Editing in the browser.** Once added, a manual edit has to pin the object so the model can't overwrite it. Signal: users want to fix recognition mistakes in the browser.
- **Erasing and crossing out** (delete operations). Signal: whiteboard users, or requests to remove things.
- **Several pages, or a new sheet.** v1 needs Clear when the paper changes. Signal: people sweeping sheets away mid-session.
- **Hosted mode** (accounts, deployed HTTPS/WSS, rate limits per user). The home server on a tailnet covers one user's own devices; viewers outside the tailnet are out. Signal: people wanting to share with viewers outside their meeting tool.
- **MCP** to read and export the board from an AI client. Signal: someone wants to use the board from such a client.
- **Code signing and notarisation** of the macOS and Windows binaries and installers, and signing of the Docker images (e.g. cosign). In v1 the `.pkg`, the `.msi` and the images are unsigned. Unsigned binaries trigger Gatekeeper and SmartScreen warnings, and Apple notarisation needs the US$99 developer account. Signal: users stuck at those warnings, or the account bought for TestFlight.
- **Splitting touching strokes.** When a drawing is already on the page as capture starts, an arrow that touches its shape is one connected piece of ink, and the model can't describe it as two things. Drawing while Inkcast watches avoids it. Now planned in milestone 8 (2026-12-04).

---

### Open questions

- **Writing without a model.** Which openly licensed handwriting recogniser, small enough to bundle in the server, could read labels offline? Not yet looked into (2026-12-04).
- **Our own shape model.** How many drawings are enough, what size of model, and how to run it in the server without a heavy runtime (our own inference code, or a small library)? Decide once drawings are being collected (2026-12-04).
