# Inkcast

Inkcast turns what you draw on paper into a clean, live diagram in your browser. A phone mounted over the desk watches the page; a rough circle with "DB" written in it shows up as a clean circle with the typed text "DB", and an arrow between two boxes becomes a clean arrow joining them. Share the browser tab in a call and keep drawing with a pen.

## Parts

- **`server/`**: the `inkcast` executable (C++20, Boost.Beast). It receives pages from the phone, finds the new ink, asks a vision model what it is, keeps the board and pushes changes to browsers. The web viewer is embedded in the binary, so a release is one file. The model can be Claude, OpenAI, Gemini, a local Ollama model or anything else with an OpenAI-compatible API (see Choosing a model). With none set up it recognises shapes, lines and arrows itself (`server/sketch/` for the geometry, plus a small bundled shape model, see Local recognition) and shows text and other ink as drawn.
- **`web/`**: the read-only browser viewer (React, Vite, Excalidraw).
- **`apps/ios/`**: the iOS capture app (SwiftUI, AVFoundation, Vision). It finds and flattens the page, waits until your hand is off it and the drawing has stopped changing, and sends the page to the server. It also saves each page, for `inkcast debug`.
- **`apps/android/`**: the Android capture app (Kotlin, CameraX), Android 9 and later. It works like the iOS app.

`protocol/examples/` holds example JSON messages that both the server tests and the web tests parse, so the two sides can't drift apart.

## Status

Version 1.0. Drawing on paper with a phone over it shows clean shapes, labels, text and arrows in the browser, tested with an iPhone XS Max, an Android 9 phone and OpenAI's models. Known limits of version 1:

- **For a network you trust only.** The phone and the browser reach the server over plain HTTP and WebSocket, with no pairing or encryption: anyone on the same network can watch the board, clear it or send pages. Over a Tailscale tailnet, `tailscale serve` adds HTTPS and keeps others out (see Docker).
- **The board lives in memory.** Restarting the server starts a new, empty board.
- **Draw while Inkcast watches.** Each new piece of ink is read on its own. A drawing that is already on the page when capture starts is read in one go, and an arrow touching a shape is then taken as part of it.
- **Phone apps are built from source** (see `apps/ios` and `apps/android`); an iPhone build signed with a free Apple ID runs for 7 days.

Saving the board, a camera view in the browser and pairing with a QR code are planned for version 2.

## Install

[GitHub Releases](https://github.com/pulbhaba/inkcast/releases) has these for each version, CI builds them for every run on `main`, and `cmake --build --preset <preset> --target package` builds them locally (see Building).

| OS | Package | Installs |
|---|---|---|
| macOS | `inkcast-<version>-macos-arm64.pkg` | `/usr/local/bin/inkcast` |
| Windows | `inkcast-<version>-windows-x64.msi` | `inkcast.exe`, with its folder added to the PATH |
| Debian, Ubuntu | `inkcast_<version>_<arch>.deb` | `/usr/bin/inkcast` |
| Fedora, RHEL | `inkcast-<version>-1.<arch>.rpm` | `/usr/bin/inkcast` |

Each OS also gets a `.tar.gz` or `.zip` with the bare binary. The packages are unsigned, so macOS and Windows warn before installing them.

### Docker

The image (linux/amd64 and linux/arm64) runs the server on port 8686 and keeps its state in the `/data` volume:

```sh
docker run -d -p 127.0.0.1:8686:8686 -e INKCAST_PROVIDER=openai -e INKCAST_MODEL=gpt-6-astra -e OPENAI_API_KEY \
  -v inkcast-data:/data ghcr.io/pulbhaba/inkcast:latest
```

Tagged releases publish it to `ghcr.io/pulbhaba/inkcast`; `docker build -t inkcast .` builds it from a checkout. To reach it from a phone on your network, publish the port on all addresses (`-p 8686:8686`) rather than localhost only. `docker-compose.example.yml` shows the same setup for Compose.

On a home server in a Tailscale tailnet, keep the port on localhost and run `tailscale serve --bg 8686` on the host: it serves Inkcast over HTTPS with the machine's `*.ts.net` certificate to devices in your tailnet only.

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
| Linux (arm64) | `linux-arm64` | GCC 13 or later, or Clang 17 or later |
| Windows (x64) | `windows` | Visual Studio 2022 or later; run from a Developer PowerShell |

```sh
cd server
cmake --preset macos
cmake --build --preset macos
ctest --preset macos
./build/macos/inkcast            # then open http://localhost:8686
```

`inkcast --port <n>` picks another port, and `inkcast --host <ip>` another listen address (the default, `127.0.0.1`, only answers this machine).

`inkcast debug [--out <dir>] <photo.jpg>...` runs photos of a page, in order, through the ink pipeline and writes each frame's ink mask and the numbered image the model would see to `inkcast-debug/`. `fixtures/` holds generated pages to try it on; `make-fixtures <dir>` regenerates them.

### Local recognition

With no model set up (`--provider local`, or no provider and no `ANTHROPIC_API_KEY`) each drawing goes through two readers. `sketch` fits geometry (a closed shape's box and turn, an open stroke's ends and head) and a small convolutional network, the [shape-recognition](https://github.com/pulbhaba/shape-recognition) model (v0.1, MIT), says what the drawing is. The model's weights (1.9 MB) are embedded in the binary; no file is read at run time and it needs no extra libraries. A drawing takes about 35 ms.

- Both agree: that kind, with `sketch`'s geometry. `sketch` finds nothing and the model is at least 80% sure of a shape or an arrow: the model's kind (an arrow's ends and head come from the longest traced stroke). They disagree, or the model says writing: ink as drawn. The model under 60% sure: `sketch` alone, as before. Writing stays ink; Inkcast doesn't read it without a model.
- `--no-shape-model` (or `INKCAST_SHAPE_MODEL=off`) turns the model off, for comparing. On the six real fixture pages 44 of 56 drawings come out as expected with it on, against 30 with `sketch` alone, and none is wrongly read in either mode, apart from one false line on the warm-light page.
- `inkcast debug` prints, per drawing, what `sketch` read, what the model said with its confidence, and which decided. [`server/third_party/shape_cnn/README.md`](server/third_party/shape_cnn/README.md) says where the model comes from and how to regenerate the weights.

### Collecting drawings

`inkcast --collect <dir>` (off by default) saves every new drawing the server finds, so a person can label them for training an openly licensed shape model: per drawing, its photo crop, its ink and its traced strokes as JSON, in a folder named for when the server started. Only the drawing is saved, never what a model or the local reader made of it, and nothing leaves the machine. While collecting, `http://localhost:8686/label` is the labelling page: it shows each drawing with its strokes over it, and a label is picked with a button or its key (1 to 9, 0, then q, w, e, r), with an optional note. `inkcast debug --collect <dir>` and `inkcast replay --collect <dir>` collect from saved photos, numbering frames by the photo's position. The files and endpoints are in [`protocol/drawings.md`](protocol/drawings.md).

## Using it

1. Start the server where the phone can reach it, with a model (see Choosing a model):

   ```sh
   export OPENAI_API_KEY=sk-...
   inkcast --host 0.0.0.0 --provider openai --model gpt-6-astra
   ```

   On macOS, allow incoming connections when the firewall asks.
2. Open `http://<computer>:8686/` in a browser, where `<computer>` is the computer's address on the network, such as `192.168.1.20`. Share this tab in your call.
3. In the phone app, type the same address (`192.168.1.20` means port 8686), mount the phone over a blank page, press **Find page** (or drag the corners onto the page) and **Start**.
4. Draw. Lift the pen and move your hand off the page: a moment later the browser shows what you drew. Draw one thing at a time: a shape, then its label, then the arrow.
5. **Clear** in the browser starts a new sheet. **Export** saves the board as SVG, PNG or JSON.

## Choosing a model

The server sends each page's new ink, with numbered boxes drawn around it, to a vision model and asks what each numbered piece is. Code decides where things are; the model only says what they are, so any model that reads images can do it. Pick one with `--provider` and `--model`, or with the `INKCAST_PROVIDER` and `INKCAST_MODEL` environment variables (handy in Docker):

| Provider | `--provider` | Key | Notes |
|---|---|---|---|
| Anthropic Claude | `anthropic` | `ANTHROPIC_API_KEY` | The default when that key is set; the model defaults to `claude-haiku-5-5` |
| OpenAI | `openai` | `OPENAI_API_KEY` | |
| Google Gemini | `gemini` | `GEMINI_API_KEY` | Through Gemini's OpenAI-compatible endpoint |
| OpenRouter | `openrouter` | `OPENROUTER_API_KEY` | One key for many providers' models |
| Ollama | `ollama` | none | A local model on `http://localhost:11434/v1`; nothing leaves your machine |
| Anything else | `openai-compatible` | `INKCAST_API_KEY`, if it needs one | Any server with OpenAI's Chat Completions API (LM Studio, vLLM, a cloud provider): give `--base-url` |
| None | `local` | none | Shapes, lines and arrows only; text stays as drawn |

`--effort` (or `INKCAST_EFFORT`) sets how hard a reasoning model thinks; the default is `low`. On a page of a dozen shapes, `gpt-6-luna` answered in about 3 s with `--effort none`, 8–9 s with `low`, and 20–35 s when left to its own default. On a full page of nine shapes, four arrows and two words, `gpt-6-astra` at `low` answered in about 5 s and got everything; `gpt-6-luna` at `low` took 9–12 s and missed an arrow. A model that won't take the setting is asked without it.

Every provider but `anthropic` needs `--model`, naming one of its models that reads images. `--base-url` points any provider somewhere else, such as Ollama on another machine. `INKCAST_API_KEY`, if set, is used in place of the provider's own key variable.

```sh
inkcast --provider openai --model gpt-6-astra
inkcast --provider ollama --model qwen2.5vl
inkcast replay --provider gemini --model <model> ../fixtures/*.jpg   # try a model on the fixture pages
```

Cheap models vary. On the fixture pages, `gpt-6-sol` read a label written inside a box as that box's text, while `gpt-6-luna` and `gpt-5.4-mini` read the label correctly but drew it as a second box. `inkcast replay` is the quickest way to try a model before a session.

Another API family (one that isn't Anthropic's or OpenAI-compatible) is a new `ModelApi` in `server/src/interpret/`: it builds the request and reads the answer, and shares the prompt, schema and answer parsing in `answer.cpp`.

## Licence

[AGPL-3.0](LICENSE). If you run a modified copy as a service, you must publish its source.
