#include "interpret/providers.hpp"

#include <algorithm>
#include <utility>

#include "interpret/anthropic_api.hpp"
#include "interpret/http_client.hpp"
#include "interpret/local_interpreter.hpp"
#include "interpret/model_interpreter.hpp"
#include "interpret/openai_chat_api.hpp"

namespace inkcast::interpret {
namespace {

constexpr std::string_view local_name = "local";

std::string provider_names() {
  std::string names;
  for (const auto& provider : providers()) {
    names += std::string(provider.name) + ", ";
  }
  return names + std::string(local_name);
}

ModelSetup local_setup(bool shape_model) {
  auto interpreter = std::make_unique<LocalInterpreter>();
  interpreter->use_shape_model = shape_model;
  return {.interpreter = std::move(interpreter),
          .description = shape_model
                             ? "No AI model is set up: shapes, lines and arrows are read locally, with the bundled shape model."
                             : "No AI model is set up: simple shapes, lines and arrows are read locally (shape model off).",
          .warning = "No AI model is set up (see inkcast --help), so only simple shapes, lines and arrows are read; "
                     "text and other ink are shown as drawn."};
}

}  // namespace

const std::vector<Provider>& providers() {
  static const std::vector<Provider> all = {
      {"anthropic", "Claude", ApiKind::anthropic, "https://api.anthropic.com", "ANTHROPIC_API_KEY", true, "claude-haiku-5-5"},
      {"openai", "OpenAI", ApiKind::openai_chat, "https://api.openai.com/v1", "OPENAI_API_KEY", true, ""},
      {"gemini", "Gemini", ApiKind::openai_chat, "https://generativelanguage.googleapis.com/v1beta/openai", "GEMINI_API_KEY",
       true, ""},
      {"openrouter", "OpenRouter", ApiKind::openai_chat, "https://openrouter.ai/api/v1", "OPENROUTER_API_KEY", true, ""},
      {"ollama", "Ollama", ApiKind::openai_chat, "http://localhost:11434/v1", "", false, ""},
      {"openai-compatible", "The model server", ApiKind::openai_chat, "", "", false, ""},
  };
  return all;
}

ModelSetup make_interpreter(const ModelChoice& choice, const Environment& environment) {
  const auto pick = [&](const std::string& flag, std::string_view variable) {
    return flag.empty() ? environment(variable) : flag;
  };
  std::string name = pick(choice.provider, "INKCAST_PROVIDER");
  const std::string model = pick(choice.model, "INKCAST_MODEL");
  const std::string base_url = pick(choice.base_url, "INKCAST_BASE_URL");
  const std::string effort_flag = pick(choice.effort, "INKCAST_EFFORT");
  const std::string effort = effort_flag.empty() ? std::string(default_effort) : effort_flag;

  const std::string shape_model_setting = environment("INKCAST_SHAPE_MODEL");
  const bool shape_model = !choice.no_shape_model && shape_model_setting != "off" && shape_model_setting != "0" &&
                           shape_model_setting != "false" && shape_model_setting != "no";
  if (name.empty()) {
    if (environment("ANTHROPIC_API_KEY").empty()) {
      return local_setup(shape_model);
    }
    name = "anthropic";
  }
  if (name == local_name) {
    return local_setup(shape_model);
  }
  const auto& all = providers();
  const auto found = std::find_if(all.begin(), all.end(), [&](const Provider& provider) { return provider.name == name; });
  if (found == all.end()) {
    throw ModelChoiceError("unknown provider '" + name + "'; use one of " + provider_names());
  }
  const Provider& provider = *found;

  std::string api_key = environment("INKCAST_API_KEY");
  if (api_key.empty() && !provider.key_variable.empty()) {
    api_key = environment(provider.key_variable);
  }
  if (provider.needs_key && api_key.empty()) {
    throw ModelChoiceError("the " + name + " provider needs an API key: set " + std::string(provider.key_variable) +
                           " (or INKCAST_API_KEY)");
  }
  const std::string model_id = model.empty() ? std::string(provider.default_model) : model;
  if (model_id.empty()) {
    throw ModelChoiceError("the " + name + " provider needs --model (or INKCAST_MODEL): one of its models that reads images");
  }
  const std::string base_text = base_url.empty() ? std::string(provider.base_url) : base_url;
  if (base_text.empty()) {
    throw ModelChoiceError("the " + name + " provider needs --base-url (or INKCAST_BASE_URL), such as http://localhost:1234/v1");
  }
  const auto base = parse_url(base_text);
  if (!base) {
    throw ModelChoiceError("'" + base_text + "' is not an http:// or https:// URL");
  }

  std::unique_ptr<ModelApi> api;
  if (provider.api == ApiKind::anthropic) {
    api = std::make_unique<AnthropicApi>(api_key, model_id, effort);
  } else {
    api = std::make_unique<OpenAiChatApi>(api_key, model_id, std::string(provider.display_name), effort);
  }
  return {.interpreter = std::make_unique<ModelInterpreter>(std::move(api), ModelInterpreterOptions{.base = *base}),
          .description = "Asking " + model_id + " (" + name + ") at " + base_text + ", effort " + effort + ".",
          .warning = std::nullopt};
}

}  // namespace inkcast::interpret
