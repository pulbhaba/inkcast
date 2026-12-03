# Inkcast for iOS

The iOS capture app. It locks the camera over a sheet of paper, finds the page with Vision (or you drag its corners), flattens it, waits until no hand is over the page and the drawing has stopped changing, and sends the page as a JPEG to the Inkcast server on your computer, over the local network.

It also saves each frame, sent or not, in its Documents folder: the Files app shows them under **On My iPhone › Inkcast › \<session\>**, and Finder shows them under the phone's **Files** tab. Run them through the server's ink pipeline on your computer:

```sh
inkcast debug --out inkcast-debug ~/Downloads/20261203-141500/frame-*.jpg
```

`inkcast-debug/` then holds each frame's ink mask and the marked image the model will be sent.

It needs iOS 17 or later, so it runs on an iPhone XS or XR and newer.

## Install

An iOS app has to be signed before it installs, and a free Apple ID can sign one for your own phone, for 7 days at a time.

- **On Linux, Windows (WSL) or macOS, with xtool:** `xtool dev` builds the app, signs it with your Apple ID and installs it on the phone over USB (see Building).
- **On a Mac, with Xcode:** build it in Xcode (see Building), pick your phone and press Run.
- **Without either:** CI builds an unsigned `Inkcast-unsigned.ipa` on every run on `main` (the `inkcast-ios` artifact). A sideloading tool that signs with your Apple ID, such as Sideloadly or AltStore, can install it.

## Use

1. On the computer, start the server so the phone can reach it: `inkcast --host 0.0.0.0`. It listens on port 8686 and has no pairing or encryption yet, so do this only on a network you trust.
2. Open `http://<computer>:8686/` in a browser, where `<computer>` is the computer's address on the network, such as `192.168.0.97`, to watch the board.
3. Mount the phone over the page, so the whole sheet is in view.
4. Type the same address into the server field, such as `192.168.0.97:8686` (`192.168.0.97` alone means port 8686 too). The app remembers it. Leave the field empty to only save frames.
5. Press **Find page**, or drag the four corners onto the page's corners.
6. Pick how often to look (every 1, 2 or 3 s) and press **Start**. The camera's focus, exposure and white balance lock until you pause. The first start asks to find devices on your local network: allow it, or the app can't reach the server.
7. Draw. The status line shows each tick: *Hand over the page*, *Page changing*, *No new ink*, or *Saved frame N*. The line under it shows the server: *Connecting*, *Connected*, or *Can't reach the server* (it keeps trying, waiting up to 30 s between tries), and how many frames it has sent. A frame that comes while the server is out of reach is saved but not sent; the next one brings the board up to date.
8. **Share** sends the session's frames to another app (AirDrop to a Mac, say). **New session** starts a new folder.

## Building

The app builds two ways from the same sources and `Inkcast/Info.plist`: as a Swift package (`Package.swift`, `xtool.yml`) with [xtool](https://xtool.sh), or as an Xcode project (`project.yml`).

A free Apple ID needs a bundle identifier no one else has used, so if you build it with your own Apple ID, change `tech.akbo.inkcast` to an identifier of your own, such as `com.<you>.inkcast`, in `xtool.yml` or in Xcode.

### xtool

Follow xtool's [installation guide](https://xtool.sh/documentation/xtooldocs/installation-linux): the Swift toolchain, `usbmuxd`, `Xcode.xip` downloaded with your Apple ID, then `xtool setup`. Then, with the phone plugged in:

```sh
cd apps/ios
xtool dev
```

The first run asks you to trust the computer on the phone and to turn on Developer Mode, and the app opens only after you trust your Apple ID under **Settings › General › VPN & Device Management**. `xtool dev build --ipa` builds without a phone.

### Xcode

You need Xcode 16 or later and [XcodeGen](https://github.com/yonaskolb/XcodeGen), which writes the Xcode project from `project.yml`:

```sh
brew install xcodegen
cd apps/ios
xcodegen generate
open Inkcast.xcodeproj
```

In Xcode, choose your team under **Signing & Capabilities**.

### Tests

The page logic lives in the `InkcastCore` package, with no Apple frameworks, so its tests run anywhere Swift does:

```sh
swift test --package-path InkcastCore
```
