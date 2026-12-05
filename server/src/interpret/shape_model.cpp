#include "interpret/shape_model.hpp"

#include <string>

#include "shape_cnn.hpp"

namespace inkcast::interpret {

struct ShapeModel::Impl {
  shape_cnn::Model model = shape_cnn::Model::from_bytes(shape_model_bytes().data(), shape_model_bytes().size());
};

ShapeModel::ShapeModel() : impl_(std::make_shared<const Impl>()) {}

const ShapeModel& ShapeModel::instance() {
  static const ShapeModel model;
  return model;
}

namespace {

/** The class names are the drawing labels of protocol/drawings.md. */
ShapeGuess guess_of(const std::string& label, float probability) {
  ShapeGuess guess{.probability = probability};
  if (label == "writing") {
    guess.writing = true;
    return guess;
  }
  if (label == "curved-connector") {
    guess.kind = sketch::Kind::curve;
  } else if (label == "elbow-connector") {
    guess.kind = sketch::Kind::elbow;
  } else {
    for (const auto kind : {sketch::Kind::rectangle, sketch::Kind::ellipse, sketch::Kind::diamond, sketch::Kind::triangle,
                            sketch::Kind::pentagon, sketch::Kind::hexagon, sketch::Kind::star, sketch::Kind::line,
                            sketch::Kind::arrow}) {
      if (label == sketch::name(kind)) {
        guess.kind = kind;
      }
    }
  }
  return guess;
}

}  // namespace

std::optional<ShapeGuess> ShapeModel::classify(int width, int height, std::span<const std::uint8_t> bits) const {
  if (width <= 0 || height <= 0 || bits.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> ink(bits.size());
  bool any = false;
  for (std::size_t i = 0; i < bits.size(); ++i) {
    ink[i] = bits[i] != 0 ? 255 : 0;
    any = any || bits[i] != 0;
  }
  if (!any) {
    return std::nullopt;
  }
  const auto prediction = impl_->model.predict(ink.data(), width, height, width);
  return guess_of(prediction.label, prediction.probability);
}

}  // namespace inkcast::interpret
