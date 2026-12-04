#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace inkcast::collect {

/** A collected drawing as the labelling page lists it. */
struct ListedDrawing {
  std::string id;
  /** The person's label, if the drawing has a valid one. */
  std::optional<std::string> label;
};

/** One of a drawing's files, read from disk. */
struct StoredFile {
  std::string bytes;
  std::string_view mime;
};

enum class LabelSaved {
  saved,
  /** The body isn't a valid label for this drawing. */
  invalid,
  /** No such drawing. */
  not_found,
  /** The label couldn't be written. */
  failed,
};

/**
 * The collected drawings under `--collect`'s directory, for the labelling page's endpoints. Every
 * folder and file name is checked against the names in `protocol/drawings.md` before it is joined to
 * the directory, so nothing outside it can be read or written.
 */
class DrawingStore {
 public:
  explicit DrawingStore(std::filesystem::path root);

  /** Every drawing, newest first: by folder, then frame, then region, each from the last. */
  [[nodiscard]] std::vector<ListedDrawing> list() const;

  /** `<name>.json`, `.jpg`, `.png` or `.label.json` in a run's folder; empty when the names are wrong or it is missing. */
  [[nodiscard]] std::optional<StoredFile> file(std::string_view folder, std::string_view file) const;

  /** Checks `body` is a label for `<folder>/<name>` and writes it as `<name>.label.json`. */
  [[nodiscard]] LabelSaved save_label(std::string_view folder, std::string_view name, std::string_view body) const;

 private:
  std::filesystem::path root_;
};

}  // namespace inkcast::collect
