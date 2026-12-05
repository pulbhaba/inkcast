# iPhone test notes: local reader with the shape model

## Start the server

```sh
cd /home/pula/Personal/inkcast/server
./build/linux/inkcast --host 0.0.0.0 --provider local
```

(Rebuild first if needed: `cmake --build --preset linux`.) The default port is 8686; add `--port <n>` if it is taken.
Find the computer's LAN address with `ip -4 addr` (it was 192.168.0.97 on the wlp2s0 interface).
Open `http://192.168.0.97:8686/` in a browser on the computer: that is the board.

## Connect the iPhone

There is no QR code or pairing yet (planned for v2). In the Inkcast app, type the computer's address
(for example `192.168.0.97`; port 8686 is implied), mount the phone over a blank page, press **Find page**
(or drag the corners), then **Start**. Phone and computer must be on the same network, and the firewall must
allow port 8686. The phone protocol did not change, so the app needs no update.

## What to draw

Lift the pen and move your hand off the page; a moment later the board updates. One thing at a time:

1. Single shapes, each alone: rectangle, circle/oval, diamond, triangle, pentagon, hexagon, star.
2. A label (a word or digit) inside one shape: it stays as ink, by design.
3. A straight line, then an arrow between two shapes (draw the head clearly, with two barbs).
4. Optional: curved and elbow connectors.

The server console and `inkcast debug <photo.jpg>` show, per drawing, what `sketch` read, what the model said and
its confidence, and which decided.

## A/B without the model

Stop the server and restart it with `--no-shape-model` (or `INKCAST_SHAPE_MODEL=off`):

```sh
./build/linux/inkcast --host 0.0.0.0 --provider local --no-shape-model
```

Draw the same things and compare. On the fixture pages the model reads 44 of 56 drawings right, against 30
without it (one false line on the warm-light page in both modes).

## Known weaknesses

- Warm or dim light with faint ink: shapes are often missed or become a false line (the warm iPhone fixture page
  scores only 5 of 14).
- Arrows with a hooked or faint head may stay ink or get the head at the wrong end.
- Writing (words, digits) is never read without an AI model; it is shown as drawn ink.
- Drawings that touch or overlap are read as one region and usually stay ink; draw one thing at a time.
