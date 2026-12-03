# Inkcast for iOS

The iOS capture app. It locks the camera over a sheet of paper, finds the page with Vision (or you drag its corners), flattens it, waits until no hand is over the page and the drawing has stopped changing, and saves the page as a JPEG.

The server can't take frames from a phone yet (milestone 4), so for now the app saves each frame instead of sending it, in its Documents folder: the Files app shows them under **On My iPhone › Inkcast › \<session\>**, and Finder shows them under the phone's **Files** tab. Run them through the server's ink pipeline on your computer:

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

1. Mount the phone over the page, so the whole sheet is in view.
2. Press **Find page**, or drag the four corners onto the page's corners.
3. Pick how often to look (every 1, 2 or 3 s) and press **Start**. The camera's focus, exposure and white balance lock until you pause.
4. Draw. The status line shows each tick: *Hand over the page*, *Page changing*, *No new ink*, or *Saved frame N*.
5. **Share** sends the session's frames to another app (AirDrop to a Mac, say). **New session** starts a new folder.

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
