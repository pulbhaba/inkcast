#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>

#include "cli/command.hpp"
#include "collect/collector.hpp"
#include "debug/debug_command.hpp"
#include "http/http_server.hpp"
#include "interpret/providers.hpp"
#include "replay/replay_command.hpp"
#include "session/session_hub.hpp"
#include "util/overloaded.hpp"

namespace {

using namespace inkcast::cli;
namespace interpret = inkcast::interpret;

constexpr std::string_view usage =
    "Usage: inkcast [--host <ip>] [--port <number>] [--collect <dir>] [--no-shape-model] [<model options>]\n"
    "                                         run the server (default 127.0.0.1:8686)\n"
    "       inkcast debug [--out <dir>] [--collect <dir>] [--no-shape-model] <photo.jpg>...\n"
    "                                         run photos through the ink pipeline, and show how the local\n"
    "                                         reader (sketch and the shape model) reads each drawing\n"
    "       inkcast replay [--out <dir>] [--collect <dir>] [--no-shape-model] [<model options>] <photo.jpg>...\n"
    "                                         run photos through the whole pipeline and print the board\n"
    "\n"
    "--collect <dir> saves each new drawing (its photo, ink and traced strokes, never what it was read\n"
    "as) under <dir>, in a folder named for the start time, for labelling at /label.\n"
    "\n"
    "Model options (or the INKCAST_PROVIDER, INKCAST_MODEL, INKCAST_BASE_URL and INKCAST_EFFORT variables):\n"
    "  --provider <name>   anthropic   Claude; ANTHROPIC_API_KEY; model defaults to claude-haiku-5-5\n"
    "                      openai      OpenAI; OPENAI_API_KEY\n"
    "                      gemini      Google Gemini; GEMINI_API_KEY\n"
    "                      openrouter  OpenRouter; OPENROUTER_API_KEY\n"
    "                      ollama      a local Ollama server, no key\n"
    "                      openai-compatible   any server with OpenAI's Chat Completions API; needs\n"
    "                                  --base-url, and INKCAST_API_KEY if it wants a key\n"
    "                      local       no model: shapes, lines and arrows are read here\n"
    "  --model <id>        the model to ask; it must read images (needed for all but anthropic)\n"
    "  --base-url <url>    another address for the provider's API, such as http://gpu-box:11434/v1\n"
    "  --effort <level>    how hard a reasoning model thinks (default low): none and low answer in\n"
    "                      seconds, a model's own default can take half a minute. Sent as OpenAI's\n"
    "                      reasoning_effort (dropped for models that won't take it) or Claude's effort\n"
    "INKCAST_API_KEY, if set, is used in place of the provider's own key variable. With no provider,\n"
    "Claude is asked when ANTHROPIC_API_KEY is set; otherwise shapes are read locally, and text and\n"
    "other ink are shown as drawn.\n"
    "\n"
    "--no-shape-model (or INKCAST_SHAPE_MODEL=off) makes the local reader use only its geometry\n"
    "rules, without the bundled shape model, to compare the two.\n";

/** An environment variable's value, or empty. MSVC deprecates getenv, so Windows uses _dupenv_s. */
std::string environment(std::string_view variable) {
  const std::string name(variable);
#ifdef _MSC_VER
  char* value = nullptr;
  std::size_t size = 0;
  if (_dupenv_s(&value, &size, name.c_str()) != 0 || value == nullptr) {
    return {};
  }
  std::string result(value);
  std::free(value);
  return result;
#else
  const char* value = std::getenv(name.c_str());
  return value != nullptr ? value : "";
#endif
}

int run(const RunOptions& options) {
  auto model = interpret::make_interpreter(options.model, environment);
  boost::asio::io_context io;
  std::unique_ptr<inkcast::collect::Collector> collector;
  if (options.collect_dir) {
    collector = std::make_unique<inkcast::collect::Collector>(*options.collect_dir);
  }
  const auto collect_folder = collector != nullptr ? collector->folder() : std::filesystem::path{};
  inkcast::session::SessionHub hub(io.get_executor(), std::move(model.interpreter), model.warning, std::move(collector));
  inkcast::http::HttpServer server(io, {options.host, options.port}, hub, options.collect_dir);
  server.start();
  boost::asio::signal_set signals(io, SIGINT, SIGTERM);
  signals.async_wait([&io](const boost::system::error_code&, int) { io.stop(); });
  const bool local = options.host.is_loopback() || options.host.is_unspecified();
  std::cout << "Inkcast " INKCAST_VERSION " is running at http://" << (local ? "localhost" : options.host.to_string()) << ":"
            << server.port() << "/" << std::endl;
  std::cout << model.description << std::endl;
  if (options.collect_dir) {
    std::cout << "Collecting drawings in " << collect_folder.string() << "; label them at http://"
              << (local ? "localhost" : options.host.to_string()) << ":" << server.port() << "/label" << std::endl;
  }
  io.run();
  return 0;
}

int replay(const inkcast::replay::ReplayOptions& options) {
  const auto model = interpret::make_interpreter(options.model, environment);
  std::cerr << model.description << "\n";
  return inkcast::replay::run_replay(options, *model.interpreter);
}

}  // namespace

int main(int argc, char* argv[]) {
  const auto command = parse_command(std::span<char* const>(argv, static_cast<std::size_t>(argc)));
  try {
    return std::visit(inkcast::Overloaded{
                          [](const RunOptions& options) { return run(options); },
                          [](const inkcast::debug::DebugOptions& options) { return inkcast::debug::run_debug(options); },
                          [](const inkcast::replay::ReplayOptions& options) { return replay(options); },
                          [](ShowUsage) {
                            std::cout << usage;
                            return 0;
                          },
                          [](const UsageError& error) {
                            std::cerr << "inkcast: " << error.message << "\n" << usage;
                            return 2;
                          },
                      },
                      command);
  } catch (const std::exception& failure) {
    std::cerr << "inkcast: " << failure.what() << "\n";
    return 1;
  }
}
