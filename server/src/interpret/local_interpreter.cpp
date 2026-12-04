#include "interpret/local_interpreter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>

namespace inkcast::interpret {

namespace {

using namespace protocol;

RegionId region_id(const ink::Region& region) { return RegionId{std::to_string(region.number)}; }

Box box_of(const image::PixelBox& box) {
  return {.x = static_cast<double>(box.x), .y = static_cast<double>(box.y), .width = static_cast<double>(box.width),
          .height = static_cast<double>(box.height)};
}

/**
 * What the region's own new ink is: its split ink when it has some, else its box cut from the page's
 * new ink. Unknown when neither covers the region.
 */
sketch::Recognition read(const sketch::Recogniser& recogniser, const image::Mask& new_ink, const ink::Region& region) {
  const auto& box = region.box;
  if (!region.ink.bits.empty() && region.ink.width == box.width && region.ink.height == box.height) {
    return recogniser.recognise({.width = box.width, .height = box.height, .bits = region.ink.bits});
  }
  if (box.width <= 0 || box.height <= 0 || box.x < 0 || box.y < 0 || box.right() > new_ink.width ||
      box.bottom() > new_ink.height) {
    return {};
  }
  std::vector<std::uint8_t> crop(static_cast<std::size_t>(box.width) * static_cast<std::size_t>(box.height));
  for (int y = 0; y < box.height; ++y) {
    const auto row = new_ink.bits.begin() + static_cast<std::ptrdiff_t>(image::pixel_index(box.x, box.y + y, new_ink.width));
    std::copy(row, row + box.width, crop.begin() + static_cast<std::ptrdiff_t>(image::pixel_index(0, y, box.width)));
  }
  return recogniser.recognise({.width = box.width, .height = box.height, .bits = crop});
}

std::optional<ShapeKind> shape_kind(sketch::Kind kind) {
  switch (kind) {
    case sketch::Kind::rectangle: return ShapeKind::rectangle;
    case sketch::Kind::ellipse: return ShapeKind::ellipse;
    case sketch::Kind::diamond: return ShapeKind::diamond;
    case sketch::Kind::triangle: return ShapeKind::triangle;
    case sketch::Kind::pentagon: return ShapeKind::pentagon;
    case sketch::Kind::hexagon: return ShapeKind::hexagon;
    case sketch::Kind::star: return ShapeKind::star;
    default: return std::nullopt;
  }
}

/** How a connection of the kind runs; none for a kind that isn't one. */
std::optional<ConnectionRoute> connection_route(sketch::Kind kind) {
  switch (kind) {
    case sketch::Kind::line:
    case sketch::Kind::arrow: return ConnectionRoute::straight;
    case sketch::Kind::curve: return ConnectionRoute::curved;
    case sketch::Kind::elbow: return ConnectionRoute::elbow;
    default: return std::nullopt;
  }
}

/** Something a connection's end may join: an object on the board or a shape drawn in this frame. */
struct Joinable {
  ConnectionEnd end;
  Box box;
};

/** How far the point is from the box; 0 inside it. */
double distance(const Box& box, const Point& point) {
  const double dx = std::max({box.x - point.x, 0.0, point.x - (box.x + box.width)});
  const double dy = std::max({box.y - point.y, 0.0, point.y - (box.y + box.height)});
  return std::hypot(dx, dy);
}

/** The nearest joinable within `reach` of the point; of several the point is inside, the smallest. */
const Joinable* nearest(std::span<const Joinable> joinables, const Point& point, double reach) {
  const Joinable* best = nullptr;
  double best_distance = 0;
  for (const auto& joinable : joinables) {
    const double d = distance(joinable.box, point);
    if (d > reach) {
      continue;
    }
    if (best == nullptr || d < best_distance ||
        (d == best_distance && joinable.box.width * joinable.box.height < best->box.width * best->box.height)) {
      best = &joinable;
      best_distance = d;
    }
  }
  return best;
}

}  // namespace

std::vector<AiAction> LocalInterpreter::interpret(const InterpretInput& input) {
  std::vector<sketch::Recognition> found;
  found.reserve(input.regions.size());
  std::vector<Joinable> joinables;
  for (const auto& object : input.board.objects) {
    std::visit([&joinables](const auto& o) { joinables.push_back({ObjectEnd{o.id}, o.box}); }, object);
  }
  for (const auto& region : input.regions) {
    found.push_back(read(recogniser_, input.new_ink, region));
    if (shape_kind(found.back().kind)) {
      joinables.push_back({RegionEnd{region_id(region)}, box_of(region.box)});
    }
  }

  std::vector<AiAction> actions;
  for (std::size_t i = 0; i < input.regions.size(); ++i) {
    const auto& region = input.regions[i];
    const auto& recognition = found[i];
    if (const auto kind = shape_kind(recognition.kind)) {
      // The planner reads a turned shape's box and turn from the same ink.
      actions.emplace_back(ShapeAction{.region_ids = {region_id(region)}, .kind = *kind, .text = std::nullopt});
      continue;
    }
    // Excalidraw arrows have one head, so a double-headed one stays ink.
    const auto route = connection_route(recognition.kind);
    const bool headed = recognition.head_at_start || recognition.head_at_end;
    const bool connection = route && !(recognition.head_at_start && recognition.head_at_end);
    if (!connection) {
      actions.emplace_back(UncertainInkAction{.region_ids = {region_id(region)}});
      continue;
    }
    // The head is the `to` end.
    const auto on_page = [&region](const sketch::Point& p) { return Point{region.box.x + p.x, region.box.y + p.y}; };
    Point from_point = on_page(recognition.start);
    Point to_point = on_page(recognition.end);
    if (recognition.head_at_start) {
      std::swap(from_point, to_point);
    }
    const Joinable* from = nearest(joinables, from_point, join_distance);
    const Joinable* to = nearest(joinables, to_point, join_distance);
    if (from != nullptr && from == to) {
      // Both ends at one thing: only the nearer end joins it.
      (distance(from->box, from_point) <= distance(to->box, to_point) ? to : from) = nullptr;
    }
    // The planner lays a straight stroke's free end on the middle of the ink box's longer side and,
    // with neither end joined, runs it left to right or top to bottom; a stroke it would draw
    // otherwise than as drawn stays ink. A bent one it lays along the stroke itself.
    if (*route == ConnectionRoute::straight && (from == nullptr || to == nullptr)) {
      const bool wide = region.box.width >= region.box.height;
      const double along = wide ? to_point.x - from_point.x : to_point.y - from_point.y;
      const double across = wide ? to_point.y - from_point.y : to_point.x - from_point.x;
      const bool reversed = from == nullptr && to == nullptr && recognition.kind == sketch::Kind::arrow && along < 0;
      if (std::abs(across) > max_free_slope * std::abs(along) || reversed) {
        actions.emplace_back(UncertainInkAction{.region_ids = {region_id(region)}});
        continue;
      }
    }
    const auto end_of = [](const Joinable* joinable) {
      return joinable != nullptr ? std::optional<ConnectionEnd>(joinable->end) : std::nullopt;
    };
    actions.emplace_back(ConnectionAction{
        .region_ids = {region_id(region)},
        .kind = headed ? ConnectionKind::arrow : ConnectionKind::line,
        .from = end_of(from),
        .to = end_of(to),
        .route = *route,
    });
  }
  return actions;
}

}  // namespace inkcast::interpret
