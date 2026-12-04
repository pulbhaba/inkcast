#include "replay/replay_command.hpp"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

#include <nlohmann/json.hpp>

#include "board/board_store.hpp"
#include "collect/collector.hpp"
#include "protocol/json.hpp"
#include "session/frame_pipeline.hpp"
#include "util/overloaded.hpp"

namespace inkcast::replay {

namespace {

namespace fs = std::filesystem;

std::optional<image::Bytes> read_file(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    return std::nullopt;
  }
  return image::Bytes{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const image::Bytes& bytes) {
  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!stream) {
    throw std::runtime_error("cannot write " + path.string());
  }
}

}  // namespace

int run_replay(const ReplayOptions& options, interpret::VisionInterpreter& interpreter) {
  if (options.out_dir) {
    fs::create_directories(*options.out_dir);
  }
  const session::FramePipeline pipeline;
  session::PageMemory memory;
  board::BoardStore store;
  std::optional<collect::Collector> collector;
  if (options.collect_dir) {
    collector.emplace(*options.collect_dir);
  }
  int failures = 0;
  for (std::size_t i = 0; i < options.photos.size(); ++i) {
    char prefix[24];  // room for any size_t, which GCC 14 checks under -Werror
    std::snprintf(prefix, sizeof prefix, "%02zu", i + 1);
    const auto& photo = options.photos[i];
    std::cerr << prefix << ' ' << photo.filename().string() << ": ";
    const auto jpeg = read_file(photo);
    if (!jpeg) {
      std::cerr << "cannot read the file\n";
      ++failures;
      continue;
    }
    auto result = pipeline.run(*jpeg, memory, store.current(), interpreter, {});
    std::visit(Overloaded{
                   [&failures](const session::Unreadable& unreadable) {
                     std::cerr << "not a JPEG we can read (" << unreadable.message << ")\n";
                     ++failures;
                   },
                   [](const session::Skipped& skipped) {
                     std::cerr << (std::holds_alternative<ink::NoChange>(skipped.change) ? "no new ink\n" : "page disturbed, skipped\n");
                   },
                   [&failures](const session::InterpretFailed& failed) {
                     std::cerr << "no usable answer (" << failed.message << ")\n";
                     ++failures;
                   },
                   [&](session::Planned& planned) {
                     std::cerr << planned.regions.size() << " new region(s), " << planned.plan.ops.size() << " op(s)\n";
                     for (const auto& reason : planned.plan.skipped) {
                       std::cerr << "   skipped " << reason << '\n';
                     }
                     if (options.out_dir) {
                       write_file(*options.out_dir / (std::string(prefix) + "-marked.jpg"), planned.marked_jpeg);
                     }
                     if (!planned.plan.ops.empty()) {
                       store.apply(std::move(planned.plan.ops));
                     }
                     if (collector) {
                       collector->save(static_cast<std::int64_t>(i + 1), planned.page, planned.regions);
                     }
                   },
               },
               result.outcome);
    if (result.memory) {
      memory = std::move(*result.memory);
    }
  }
  const auto message = protocol::serialise(protocol::BrowserMessage{protocol::InitialStateMessage{store.current()}});
  std::cout << nlohmann::json::parse(message)["board"].dump(2) << '\n';
  return failures == 0 ? 0 : 1;
}

}  // namespace inkcast::replay
