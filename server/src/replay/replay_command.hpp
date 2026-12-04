#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "interpret/providers.hpp"
#include "interpret/vision_interpreter.hpp"

namespace inkcast::replay {

struct ReplayOptions {
  std::vector<std::filesystem::path> photos;
  /** Where to write each asked-about frame's marked image; none by default. */
  std::optional<std::filesystem::path> out_dir;
  /** `--provider`, `--model`, `--base-url` and `--effort`. */
  interpret::ModelChoice model;
  /** `--collect`: also save each new region's drawing there, numbered by the photo's position from 1. */
  std::optional<std::filesystem::path> collect_dir;
};

/**
 * Runs the photos, in order, through the live session's frame pipeline as if a phone had sent them,
 * with no sockets. Prints a line per frame to stderr and the final board as JSON to stdout.
 * Returns the process exit code.
 */
int run_replay(const ReplayOptions& options, interpret::VisionInterpreter& interpreter);

}  // namespace inkcast::replay
