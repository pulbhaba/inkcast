#pragma once

#include <filesystem>
#include <vector>

namespace inkcast::debug {

struct DebugOptions {
  std::vector<std::filesystem::path> photos;
  std::filesystem::path out_dir = "inkcast-debug";
};

/**
 * Runs the photos, in order, through the ink pipeline as if they were frames from one session.
 * Writes `NN-marked.jpg`, `NN-mask.png` and `NN-strokes.jpg` (the new ink's traced strokes) per
 * frame to the output directory and prints one line per frame. Returns the process exit code.
 */
int run_debug(const DebugOptions& options);

}  // namespace inkcast::debug
