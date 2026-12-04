#include "collect/drawing_store.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <tuple>
#include <utility>
#include <variant>

#include "collect/drawing_json.hpp"

namespace inkcast::collect {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view label_suffix = ".label.json";

struct Suffix {
  std::string_view suffix;
  std::string_view mime;
};

/** The label's suffix first, since it ends in `.json` too. */
constexpr std::array suffixes{
    Suffix{label_suffix, "application/json"},
    Suffix{".json", "application/json"},
    Suffix{".jpg", "image/jpeg"},
    Suffix{".png", "image/png"},
};

std::optional<std::string> read_text(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    return std::nullopt;
  }
  std::ostringstream content;
  content << stream.rdbuf();
  return content.str();
}

/** Sorts drawing names by frame, then region, as numbers of any length. */
auto name_key(std::string_view name) {
  const auto dash = name.find("-r");
  const auto seq = name.substr(0, dash);
  const auto region = name.substr(dash + 2);
  return std::tuple{seq.size(), seq, region.size(), region};
}

std::optional<std::string> label_of(const fs::path& folder, const std::string& folder_name, const std::string& name) {
  const auto text = read_text(folder / (name + std::string(label_suffix)));
  if (!text) {
    return std::nullopt;
  }
  const auto parsed = parse_label(*text);
  const auto* label = std::get_if<Label>(&parsed);
  if (label == nullptr || label->drawing != folder_name + "/" + name) {
    return std::nullopt;
  }
  return label->label;
}

}  // namespace

DrawingStore::DrawingStore(fs::path root) : root_(std::move(root)) {}

std::vector<ListedDrawing> DrawingStore::list() const {
  struct Found {
    std::string folder;
    std::string name;
  };
  std::vector<Found> found;
  std::error_code error;
  try {
    for (const auto& run : fs::directory_iterator(root_, error)) {
      const auto folder = run.path().filename().string();
      if (!is_folder_name(folder) || !run.is_directory(error)) {
        continue;
      }
      for (const auto& entry : fs::directory_iterator(run.path(), error)) {
        const auto file = entry.path().filename().string();
        if (!file.ends_with(".json") || file.ends_with(label_suffix)) {
          continue;
        }
        auto name = file.substr(0, file.size() - 5);
        if (is_drawing_name(name)) {
          found.push_back({folder, std::move(name)});
        }
      }
    }
  } catch (const fs::filesystem_error& failure) {
    // A folder that went away while being read: list what was found.
    std::clog << "inkcast: cannot list every drawing (" << failure.what() << ")\n";
  }
  std::ranges::sort(found, [](const Found& a, const Found& b) {
    return a.folder != b.folder ? a.folder > b.folder : name_key(a.name) > name_key(b.name);
  });
  std::vector<ListedDrawing> drawings;
  drawings.reserve(found.size());
  for (const auto& [folder, name] : found) {
    drawings.push_back({folder + "/" + name, label_of(root_ / folder, folder, name)});
  }
  return drawings;
}

std::optional<StoredFile> DrawingStore::file(std::string_view folder, std::string_view file) const {
  if (!is_folder_name(folder)) {
    return std::nullopt;
  }
  const auto suffix = std::ranges::find_if(suffixes, [file](const Suffix& s) { return file.ends_with(s.suffix); });
  if (suffix == suffixes.end() || !is_drawing_name(file.substr(0, file.size() - suffix->suffix.size()))) {
    return std::nullopt;
  }
  auto bytes = read_text(root_ / fs::path(folder) / fs::path(file));
  if (!bytes) {
    return std::nullopt;
  }
  return StoredFile{std::move(*bytes), suffix->mime};
}

LabelSaved DrawingStore::save_label(std::string_view folder, std::string_view name, std::string_view body) const {
  if (!is_folder_name(folder) || !is_drawing_name(name)) {
    return LabelSaved::not_found;
  }
  const auto dir = root_ / fs::path(folder);
  const std::string base(name);
  std::error_code error;
  if (!fs::is_regular_file(dir / (base + ".json"), error)) {
    return LabelSaved::not_found;
  }
  const auto parsed = parse_label(body);
  const auto* label = std::get_if<Label>(&parsed);
  if (label == nullptr || label->drawing != std::string(folder) + "/" + base) {
    return LabelSaved::invalid;
  }
  // Written beside it and then renamed over it, so a label is never half written.
  const auto target = dir / (base + std::string(label_suffix));
  auto partial = target;
  partial += ".partial";
  {
    std::ofstream stream(partial, std::ios::binary);
    const auto text = serialise(*label);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!stream) {
      std::clog << "inkcast: cannot write " << partial.string() << '\n';
      return LabelSaved::failed;
    }
  }
  fs::rename(partial, target, error);
  if (error) {
    std::clog << "inkcast: cannot write " << target.string() << " (" << error.message() << ")\n";
    fs::remove(partial, error);
    return LabelSaved::failed;
  }
  return LabelSaved::saved;
}

}  // namespace inkcast::collect
