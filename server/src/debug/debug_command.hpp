#pragma once

#include <filesystem>
#include <optional>
#include <vector>

namespace inkcast::debug {

struct DebugOptions {
  std::vector<std::filesystem::path> photos;
  std::filesystem::path out_dir = "inkcast-debug";
  /** `--collect`: also save each new region's drawing there, numbered by the photo's position from 1. */
  std::optional<std::filesystem::path> collect_dir;
  /** `--no-shape-model`: print the local reader's readings with `sketch` alone. */
  bool no_shape_model = false;
};

/**
 * Runs the photos, in order, through the ink pipeline as if they were frames from one session.
 * Writes `NN-marked.jpg`, `NN-mask.png` and `NN-strokes.jpg` (the new ink's traced strokes) per
 * frame to the output directory and prints one line per frame, then one per region with how the local
 * reader read it (`sketch`, the shape model, and which decided). Returns the process exit code.
 */
int run_debug(const DebugOptions& options);

}  // namespace inkcast::debug
