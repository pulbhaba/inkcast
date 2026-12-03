# Inkcast

Inkcast turns what you draw on paper into a clean, live diagram in your browser. A phone mounted over the desk watches the page; a rough circle with "DB" written in it shows up as a clean circle with the typed text "DB", and an arrow between two boxes becomes a clean arrow joining them. Share the browser tab in a call and keep drawing with a pen.

## Parts

- **`server/`**: the `inkcast` executable (C++20, Boost.Beast). It receives pages from the phone, finds the new ink, asks a vision model what it is, keeps the board and pushes changes to browsers. The web viewer is embedded in the binary, so a release is one file.
- **`web/`**: the read-only browser viewer (React, Vite, Excalidraw).
- **`apps/ios/`**: the iOS capture app (arrives in milestone 6).

`protocol/examples/` holds example JSON messages that both the server tests and the web tests parse, so the two sides can't drift apart.

## Status

Pre-release. Milestone 1 (scaffold) is done: the server answers `GET /health` and serves the viewer, which shows an empty, read-only board.

## Building

You need Node 24 with pnpm 12, CMake 3.25 or later, Ninja, a C++20 compiler and [vcpkg](https://github.com/microsoft/vcpkg) with `VCPKG_ROOT` set. vcpkg builds the server's dependencies on the first configure, which takes a while; later builds reuse them.

Build the web viewer first; the server embeds `web/dist`:

```sh
cd web
pnpm install --frozen-lockfile
pnpm build
```

Then build and test the server with the preset for your OS:

| OS | Preset | Compiler |
|---|---|---|
| macOS (Apple silicon) | `macos` | Xcode command line tools |
| macOS (Intel) | `macos-x64` | Xcode command line tools |
| Linux (x64) | `linux` | GCC 13 or later, or Clang 17 or later |
| Windows (x64) | `windows` | Visual Studio 2022 or later; run from a Developer PowerShell |

```sh
cd server
cmake --preset macos
cmake --build --preset macos
ctest --preset macos
./build/macos/inkcast            # then open http://localhost:8686
```

`inkcast --port <n>` picks another port.

`inkcast debug [--out <dir>] <photo.jpg>...` runs photos of a page, in order, through the ink pipeline and writes each frame's ink mask and the numbered image the model would see to `inkcast-debug/`. `fixtures/` holds generated pages to try it on; `make-fixtures <dir>` regenerates them.

## Licence

[AGPL-3.0](LICENSE). If you run a modified copy as a service, you must publish its source.
