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

/** A region's own ink: its split ink when it has some, else its box cut from the page's new ink. Empty when neither covers it. */
struct RegionInk {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> bits;
};

RegionInk ink_of(const image::Mask& new_ink, const ink::Region& region) {
  const auto& box = region.box;
  if (!region.ink.bits.empty() && region.ink.width == box.width && region.ink.height == box.height) {
    return {box.width, box.height, region.ink.bits};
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
  return {box.width, box.height, std::move(crop)};
}

bool closed_shape(sketch::Kind kind) {
  switch (kind) {
    case sketch::Kind::rectangle:
    case sketch::Kind::ellipse:
    case sketch::Kind::diamond:
    case sketch::Kind::triangle:
    case sketch::Kind::pentagon:
    case sketch::Kind::hexagon:
    case sketch::Kind::star: return true;
    default: return false;
  }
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

namespace {

/**
 * An arrow the model reads and `sketch` couldn't (a hooked or faint head): its ends are those of the
 * longest stroke the tracer finds, and the head is at the end with clearly more ink round it, since
 * barbs add ink the bare shaft end lacks. Empty when the stroke is closed, too short, or the ends look alike.
 */
std::optional<sketch::Recognition> arrow_from_strokes(const RegionInk& drawn) {
  const auto tracing = sketch::Tracer{}.trace({.width = drawn.width, .height = drawn.height, .bits = drawn.bits});
  if (tracing.strokes.empty() || tracing.strokes.front().closed || tracing.strokes.front().points.size() < 2) {
    return std::nullopt;
  }
  const auto& points = tracing.strokes.front().points;
  const sketch::Point first = points.front();
  const sketch::Point last = points.back();
  const double length = std::hypot(last.x - first.x, last.y - first.y);
  if (length < 8 * tracing.stroke_width) {
    return std::nullopt;
  }
  const double reach = 0.25 * length;
  const auto ink_near = [&](const sketch::Point& centre) {
    int count = 0;
    for (int y = std::max(0, static_cast<int>(centre.y - reach)); y <= std::min(drawn.height - 1, static_cast<int>(centre.y + reach)); ++y) {
      for (int x = std::max(0, static_cast<int>(centre.x - reach)); x <= std::min(drawn.width - 1, static_cast<int>(centre.x + reach)); ++x) {
        if (drawn.bits[image::pixel_index(x, y, drawn.width)] != 0 && std::hypot(x - centre.x, y - centre.y) <= reach) {
          ++count;
        }
      }
    }
    return count;
  };
  const int at_first = ink_near(first);
  const int at_last = ink_near(last);
  constexpr double clearly_more = 1.3;
  sketch::Recognition read;
  read.kind = sketch::Kind::arrow;
  read.start = first;
  read.end = last;
  if (at_last > clearly_more * at_first) {
    read.head_at_end = true;
  } else if (at_first > clearly_more * at_last) {
    read.head_at_start = true;
  } else {
    return std::nullopt;
  }
  return read;
}

}  // namespace

std::string_view LocalInterpreter::describe(Decision decision) {
  switch (decision) {
    case Decision::sketch_only: return "sketch alone";
    case Decision::agree: return "model agrees";
    case Decision::model_supplies: return "model supplies the shape";
    case Decision::model_vetoes: return "model overrules: ink as drawn";
  }
  return {};
}

LocalInterpreter::Reading LocalInterpreter::combine(const sketch::Recognition& sketch_read,
                                                    const std::optional<ShapeGuess>& guess) {
  Reading reading;
  reading.recognition = sketch_read;
  reading.sketch_kind = sketch_read.kind;
  reading.guess = guess;
  if (!guess || guess->probability < ShapeModel::confident) {
    return reading;
  }
  const auto kind = sketch_read.kind;
  if (guess->writing) {
    if (kind == sketch::Kind::unknown) {
      reading.decision = Decision::agree;
    } else {
      reading.recognition = {};
      reading.decision = Decision::model_vetoes;
    }
    return reading;
  }
  if (guess->kind == kind) {
    reading.decision = Decision::agree;
  } else if (kind == sketch::Kind::unknown) {
    if (closed_shape(guess->kind) && guess->probability >= ShapeModel::sure) {
      reading.recognition.kind = guess->kind;
      reading.decision = Decision::model_supplies;
    }
    // An open stroke `sketch` couldn't read has no ends to give: it stays ink.
  } else {
    reading.recognition = {};
    reading.decision = Decision::model_vetoes;
  }
  return reading;
}

LocalInterpreter::Reading LocalInterpreter::read_region(const InterpretInput& input, const ink::Region& region) const {
  const auto drawn = ink_of(input.new_ink, region);
  if (drawn.bits.empty()) {
    return {};
  }
  const auto recognition = recogniser_.recognise({.width = drawn.width, .height = drawn.height, .bits = drawn.bits});
  if (!use_shape_model) {
    Reading reading;
    reading.recognition = recognition;
    reading.sketch_kind = recognition.kind;
    return reading;
  }
  auto reading = combine(recognition, ShapeModel::instance().classify(drawn.width, drawn.height, drawn.bits));
  if (recognition.kind == sketch::Kind::unknown && reading.guess && !reading.guess->writing &&
      reading.guess->kind == sketch::Kind::arrow && reading.guess->probability >= ShapeModel::sure) {
    if (const auto arrow = arrow_from_strokes(drawn)) {
      reading.recognition = *arrow;
      reading.decision = Decision::model_supplies;
    }
  }
  return reading;
}

std::vector<AiAction> LocalInterpreter::interpret(const InterpretInput& input) {
  std::vector<sketch::Recognition> found;
  found.reserve(input.regions.size());
  std::vector<Joinable> joinables;
  for (const auto& object : input.board.objects) {
    std::visit([&joinables](const auto& o) { joinables.push_back({ObjectEnd{o.id}, o.box}); }, object);
  }
  for (const auto& region : input.regions) {
    found.push_back(read_region(input, region).recognition);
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
