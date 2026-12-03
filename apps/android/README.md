# Inkcast for Android

The Android capture app. It locks the camera over a sheet of paper, flattens the page to the corners you set, waits until no hand is over the page and the drawing has stopped changing, and saves the page as a JPEG.

The server can't take frames from a phone yet (milestone 4), so for now the app saves each frame to `Pictures/Inkcast/<session>/` instead of sending it. Run them through the server's ink pipeline on your computer:

```sh
inkcast debug --out inkcast-debug ~/Downloads/20261203-141500/frame-*.jpg
```

`inkcast-debug/` then holds each frame's ink mask and the marked image the model will be sent.

## Install

CI builds a debug APK on every run on `main`: download the `inkcast-android` artifact from the run, unzip it and open `app-debug.apk` on the phone, allowing installs from that app when Android asks. It needs Android 10 or later.

## Use

1. Mount the phone over the page, so the whole sheet is in view.
2. Drag the four corners onto the page's corners.
3. Pick how often to look (every 1, 2 or 3 s) and press **Start**. The camera's focus, exposure and white balance lock until you pause.
4. Draw. The status line shows each tick: *Hand over the page*, *Page changing*, *No new ink*, or *Saved frame N*.
5. **Share** sends the session's frames to another app, or copy them off with `adb pull /sdcard/Pictures/Inkcast/<session>`. **New session** starts a new folder.

## Building

You need JDK 17 or later and the Android SDK (Android Studio installs it; otherwise set `ANDROID_HOME`).

```sh
cd apps/android
./gradlew testDebugUnitTest assembleDebug
adb install app/build/outputs/apk/debug/app-debug.apk
```

The build downloads MediaPipe's hand landmarker model and checks its SHA-256.
