# shape_cnn

The shape model from [shape-recognition](https://github.com/pulbhaba/shape-recognition), release v0.1 (commit `1ab8f6a`), vendored so the server can read shapes without a vision model. It is the same author's project as Inkcast, under the MIT licence (`LICENSE` here), which AGPL-3.0 can include: the licence text and copyright notice stay with these files.

| File | What |
|---|---|
| `shape_cnn.hpp` | Unmodified `cpp/shape_cnn.hpp`: ink framing (Pillow's 8-bit box resize reproduced exactly) and the network, C++17, no dependencies |
| `shape_cnn.bin` | The weights, 1.9 MB, little-endian floats with batch norm folded in |
| `LICENSE` | MIT, copyright pulbhaba |

The weights are embedded in the `inkcast` binary at build time by `server/cmake/embed_blob.cmake`, so nothing is looked up at run time. The binary grows by about 2 MB.

## Regenerating the weights

From a shape-recognition checkout with its `.venv` set up (see its README):

```bash
.venv/bin/python export_cpp.py checkpoints/synth.pt shape_cnn.bin     # or a fine-tuned checkpoint
.venv/bin/python tools/check_cpp.py checkpoints/synth.pt shape_cnn.bin --real data/real-test
cp shape_cnn.bin <inkcast>/server/third_party/shape_cnn/
cp cpp/shape_cnn.hpp <inkcast>/server/third_party/shape_cnn/   # if it changed
```

Then update the expected answers in `server/tests/data/shape_model/expected.txt` (the Python model's class and probability for each mask there) and the commit named above.
