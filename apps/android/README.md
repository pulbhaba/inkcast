# Inkcast for Android

The Android capture app. It locks the camera over a sheet of paper, flattens the page to the corners you set, waits until no hand is over the page and the drawing has stopped changing, and sends the page to the Inkcast server on your computer over the local network.

It also saves each frame to `Pictures/Inkcast/<session>/`, whether or not it was sent. Run them through the server's ink pipeline on your computer:

```sh
inkcast debug --out inkcast-debug ~/Downloads/20261203-141500/frame-*.jpg
```

`inkcast-debug/` then holds each frame's ink mask and the marked image the model will be sent.

## Install

CI builds a debug APK on every run on `main`: download the `inkcast-android` artifact from the run, unzip it and open `app-debug.apk` on the phone, allowing installs from that app when Android asks. It needs Android 9 or later; on Android 9 it also asks for storage, to save frames.

## Use

1. On your computer, run the server so the phone can reach it: `inkcast --host 0.0.0.0`. Until pairing and TLS arrive in milestone 5 the link is plain and unauthenticated, so do this only on a network you trust.
2. Mount the phone over the page, so the whole sheet is in view.
3. Type the computer's address into **Server**, such as `192.168.0.97:8686` (8686 is the default port, so `192.168.0.97` is enough; a full `ws://192.168.0.97:8686/phone` works too). The app remembers it. Leave it empty to only save frames.
4. Drag the four corners onto the page's corners.
5. Pick how often to look (every 1, 2 or 3 s) and press **Start**. The camera's focus, exposure and white balance lock until you pause, and the app connects to the server: the line under the status shows *Connecting…*, *Connected to 192.168.0.97:8686*, or *Can't reach 192.168.0.97:8686, retrying*, with the frames sent so far.
6. Draw. The status line shows each tick: *Hand over the page*, *Page changing*, *No new ink*, or *Sent frame N* (*Saved frame N* while not connected; frames aren't queued, as the next one holds the same ink).
7. Watch the board in a browser at `http://192.168.0.97:8686/`, or whatever the computer's address is.
8. **Pause** disconnects. **Share** sends the session's frames to another app, or copy them off with `adb pull /sdcard/Pictures/Inkcast/<session>`. **New session** starts a new folder.

## Building

You need JDK 17 or later and the Android SDK (Android Studio installs it; otherwise set `ANDROID_HOME`).

```sh
cd apps/android
./gradlew testDebugUnitTest assembleDebug
adb install app/build/outputs/apk/debug/app-debug.apk
```

The build downloads MediaPipe's hand landmarker model and checks its SHA-256.
