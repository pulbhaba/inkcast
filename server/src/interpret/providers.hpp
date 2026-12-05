#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "interpret/vision_interpreter.hpp"

namespace inkcast::interpret {

/** Which API a provider speaks. */
enum class ApiKind { anthropic, openai_chat };

/** A model provider Inkcast knows by name. */
struct Provider {
  std::string_view name;
  /** For messages: "OpenAI", "Gemini". */
  std::string_view display_name;
  ApiKind api;
  /** Empty when the user must give `--base-url`. */
  std::string_view base_url;
  /** The environment variable with the API key; empty when the provider takes none. */
  std::string_view key_variable;
  bool needs_key;
  /** Empty when the user must give `--model`. */
  std::string_view default_model;
};

/** Every named provider; `local` (the offline recogniser) isn't one of them. */
[[nodiscard]] const std::vector<Provider>& providers();

/** The effort models are asked to spend, unless `--effort` says otherwise: quick, and taken by every reasoning model. */
inline constexpr std::string_view default_effort = "low";

/**
 * What the user asked for, from flags; an empty field falls back to `INKCAST_PROVIDER`, `INKCAST_MODEL`,
 * `INKCAST_BASE_URL` or `INKCAST_EFFORT`.
 */
struct ModelChoice {
  std::string provider;
  std::string model;
  std::string base_url;
  /** How hard a reasoning model thinks: OpenAI's `reasoning_effort`, Claude's `effort`. */
  std::string effort;
  /** `--no-shape-model`: the local reader uses `sketch` alone, without the shape model. Also set by `INKCAST_SHAPE_MODEL=off`. */
  bool no_shape_model = false;
};

/** Reads an environment variable; empty when it isn't set. Injected so tests don't touch the real environment. */
using Environment = std::function<std::string(std::string_view name)>;

struct ModelSetup {
  std::unique_ptr<VisionInterpreter> interpreter;
  /** One line for the console: which model, where, or that shapes are read locally. */
  std::string description;
  /** For browsers when there is no model, so they know why text and other ink show as drawn. */
  std::optional<std::string> warning;
};

/** A choice that can't work: an unknown provider, a missing key, model or base URL, a bad URL. */
class ModelChoiceError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/**
 * The interpreter for `choice`. With no provider: Claude when `ANTHROPIC_API_KEY` is set, else the
 * offline recogniser (as `local` does). `INKCAST_API_KEY` overrides the provider's own key variable.
 * Throws `ModelChoiceError`.
 */
[[nodiscard]] ModelSetup make_interpreter(const ModelChoice& choice, const Environment& environment);

}  // namespace inkcast::interpret
