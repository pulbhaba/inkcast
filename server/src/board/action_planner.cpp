#include "board/action_planner.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <variant>

#include "sketch/sketch.hpp"
#include "util/overloaded.hpp"

namespace inkcast::board {
namespace {

using namespace protocol;

Box box_of(const BoardObject& object) {
  return std::visit([](const auto& alternative) { return alternative.box; }, object);
}

const ObjectId& id_of(const BoardObject& object) {
  return std::visit([](const auto& alternative) -> const ObjectId& { return alternative.id; }, object);
}

Point centre(const Box& box) { return {box.x + box.width / 2, box.y + box.height / 2}; }

double distance(const Point& a, const Point& b) { return std::hypot(a.x - b.x, a.y - b.y); }

/** Whether `a` is nearer the object's centre than `b` is. */
bool nearer(const Point& a, const Point& b, const BoardObject& object) {
  const Point middle = centre(box_of(object));
  return distance(a, middle) < distance(b, middle);
}

bool contains(const Box& box, const Point& point) {
  return point.x >= box.x && point.x <= box.x + box.width && point.y >= box.y && point.y <= box.y + box.height;
}

/** The sketch kind whose outline a polygon shape kind fills its box with; unknown for the other kinds. */
sketch::Kind polygon_kind(ShapeKind kind) {
  switch (kind) {
    case ShapeKind::triangle: return sketch::Kind::triangle;
    case ShapeKind::pentagon: return sketch::Kind::pentagon;
    case ShapeKind::hexagon: return sketch::Kind::hexagon;
    case ShapeKind::star: return sketch::Kind::star;
    case ShapeKind::rectangle:
    case ShapeKind::ellipse:
    case ShapeKind::diamond: break;
  }
  return sketch::Kind::unknown;
}

/** The fraction of (x, y) at which the ray from the middle of the outline toward it crosses the outline. */
double outline_reach(std::span<const sketch::Point> corners, double x, double y) {
  double nearest = 0;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const sketch::Point from = corners[i];
    const sketch::Point to = corners[(i + 1) % corners.size()];
    const double side_x = to.x - from.x;
    const double side_y = to.y - from.y;
    const double denominator = x * side_y - y * side_x;
    if (denominator == 0) {
      continue;
    }
    const double t = (from.x * side_y - from.y * side_x) / denominator;
    const double s = (from.x * y - from.y * x) / denominator;
    if (t > 0 && s >= 0 && s <= 1 && (nearest == 0 || t < nearest)) {
      nearest = t;
    }
  }
  return nearest;
}

/** Where a ray from the object's centre toward `target` crosses the object's outline, turned as the shape is. */
Point edge_toward(const BoardObject& object, const Point& target) {
  const Box box = box_of(object);
  const Point middle = centre(box);
  const auto* shape = std::get_if<ShapeObject>(&object);
  const ShapeKind kind = shape != nullptr ? shape->kind : ShapeKind::rectangle;
  const double turn = (shape != nullptr ? shape->rotation : 0) * std::numbers::pi / 180;
  // The target in the shape's own axes, before it was turned.
  const double c = std::cos(turn);
  const double s = std::sin(turn);
  const double dx = (target.x - middle.x) * c + (target.y - middle.y) * s;
  const double dy = -(target.x - middle.x) * s + (target.y - middle.y) * c;
  const double half_width = box.width / 2;
  const double half_height = box.height / 2;
  if (half_width <= 0 || half_height <= 0 || (dx == 0 && dy == 0)) {
    return middle;
  }
  const double across = std::abs(dx) / half_width;
  const double down = std::abs(dy) / half_height;
  double reach = 0;  // the fraction of (dx, dy) at which the ray meets the outline
  switch (kind) {
    case ShapeKind::rectangle: reach = 1 / std::max(across, down); break;
    case ShapeKind::ellipse: reach = 1 / std::hypot(across, down); break;
    case ShapeKind::diamond: reach = 1 / (across + down); break;
    case ShapeKind::triangle:
    case ShapeKind::pentagon:
    case ShapeKind::hexagon:
    case ShapeKind::star: reach = outline_reach(sketch::outline(polygon_kind(kind)), dx / half_width, dy / half_height); break;
  }
  return {middle.x + (dx * c - dy * s) * reach, middle.y + (dx * s + dy * c) * reach};
}

/** The point `along` pixels along the path from its start. */
Point at_length(std::span<const Point> path, double along) {
  for (std::size_t i = 1; i < path.size(); ++i) {
    const double step = distance(path[i - 1], path[i]);
    if (along <= step && step > 0) {
      const double t = along / step;
      return {path[i - 1].x + (path[i].x - path[i - 1].x) * t, path[i - 1].y + (path[i].y - path[i - 1].y) * t};
    }
    along -= step;
  }
  return path.back();
}

/** What the planner reads in a connection's ink: points along the stroke, in page pixels, and what kind of stroke it is. */
struct Drawn {
  std::vector<Point> points;
  sketch::Kind kind = sketch::Kind::unknown;
};

/** The region's own ink as a sketch bitmap, if it has any. */
std::optional<sketch::Bitmap> bitmap_of(const ink::Region& region) {
  if (region.ink.bits.empty() || region.ink.width != region.box.width || region.ink.height != region.box.height) {
    return std::nullopt;
  }
  return sketch::Bitmap{.width = region.box.width, .height = region.box.height, .bits = region.ink.bits};
}

/**
 * The stroke drawn in the region, read from its ink: a curve's or an elbow's points, a line's ends, or
 * else five points along the longest traced stroke. A head drawn at the start turns it round, so any
 * single head is at the end. Empty when the region has no ink.
 */
Drawn drawn_stroke(const ink::Region& region) {
  const auto bitmap = bitmap_of(region);
  if (!bitmap) {
    return {};
  }
  const auto on_page = [&region](const sketch::Point& p) { return Point{region.box.x + p.x, region.box.y + p.y}; };
  Drawn drawn;
  const auto read = sketch::Recogniser{}.recognise(*bitmap);
  if (!read.path.empty() || read.kind == sketch::Kind::line || read.kind == sketch::Kind::arrow) {
    drawn.kind = read.kind;
    for (const auto& p : read.path.empty() ? std::vector<sketch::Point>{read.start, read.end} : read.path) {
      drawn.points.push_back(on_page(p));
    }
    if (read.head_at_start && !read.head_at_end) {
      std::ranges::reverse(drawn.points);
    }
    return drawn;
  }
  const auto tracing = sketch::Tracer{}.trace(*bitmap);
  if (tracing.strokes.empty() || tracing.strokes[0].points.size() < 2) {
    return {};
  }
  std::vector<Point> line;
  for (const auto& p : tracing.strokes[0].points) {
    line.push_back(on_page(p));
  }
  double length = 0;
  for (std::size_t i = 1; i < line.size(); ++i) {
    length += distance(line[i - 1], line[i]);
  }
  for (int i = 0; i <= 4; ++i) {
    drawn.points.push_back(at_length(line, length * i / 4));
  }
  return drawn;
}

/** Whether the leg from `a` to `b` runs across the page rather than down it. */
bool runs_across(const Point& a, const Point& b) { return std::abs(b.x - a.x) >= std::abs(b.y - a.y); }

/**
 * Where a leg leaving the object along an axis, toward `toward`, starts: the middle of the object's
 * side that faces that way.
 */
Point side_toward(const BoardObject& object, bool across, const Point& from, const Point& toward) {
  const Point middle = centre(box_of(object));
  const double far = 1e6;
  if (across) {
    return edge_toward(object, {middle.x + (toward.x >= from.x ? far : -far), middle.y});
  }
  return edge_toward(object, {middle.x, middle.y + (toward.y >= from.y ? far : -far)});
}

/** One more than the highest `<prefix><number>` id, so new ids never repeat the board's. */
template <class Items, class GetId>
int next_number(const Items& items, char prefix, GetId get_id) {
  int highest = 0;
  for (const auto& item : items) {
    const std::string& id = get_id(item).value;
    int number = 0;
    const char* first = id.data() + 1;
    const char* last = id.data() + id.size();
    if (id.size() > 1 && id[0] == prefix) {
      const auto [end, error] = std::from_chars(first, last, number);
      if (error == std::errc{} && end == last) {
        highest = std::max(highest, number);
      }
    }
  }
  return highest + 1;
}

/** What a connection's end resolves to: nothing known (skip the action), no object, or an object. */
struct End {
  bool known = true;
  const BoardObject* object = nullptr;
};

/** Plans one answer. Objects and their updates are tracked as they would be after the ops so far. */
class Planning {
 public:
  Planning(std::span<const ink::Region> regions, const Board& board)
      : objects_(board.objects),
        next_object_(next_number(board.objects, 'o', id_of)),
        next_connection_(next_number(board.connections, 'c', [](const Connection& c) -> const ConnectionId& { return c.id; })) {
    for (const auto& region : regions) {
      regions_.emplace(std::to_string(region.number), &region);
    }
  }

  void shape(const ShapeAction& action) {
    const auto box = take_regions(action.region_ids, "shape");
    if (!box) {
      return;
    }
    // An ellipse is the one inscribed in the box, so the bounds fit both kinds.
    ShapeObject shape{.id = new_object_id(), .kind = action.kind, .box = *box, .text = action.text,
                      .region_ids = action.region_ids, .rotation = 0};
    if (action.region_ids.size() == 1) {
      turn_as_drawn(shape, *regions_.at(action.region_ids.front().value));
    }
    create(std::move(shape));
  }

  void text(const TextAction& action) {
    const auto box = take_regions(action.region_ids, "text");
    if (!box) {
      return;
    }
    if (auto* shape = innermost_shape_around(centre(*box))) {
      shape->text = shape->text ? *shape->text + " " + action.text : action.text;
      shape->region_ids.insert(shape->region_ids.end(), action.region_ids.begin(), action.region_ids.end());
      remember_regions(action.region_ids, shape->id);
      record_update(*shape);
      return;
    }
    create(TextObject{.id = new_object_id(), .box = *box, .text = action.text, .region_ids = action.region_ids});
  }

  void uncertain_ink(const UncertainInkAction& action) {
    const auto box = take_regions(action.region_ids, "uncertainInk");
    if (box) {
      create(InkObject{.id = new_object_id(), .box = *box, .region_ids = action.region_ids});
    }
  }

  void connection(const ConnectionAction& action) {
    // Ends are checked before the regions are taken, so a skipped connection leaves its regions free.
    const End from = resolve(action.from);
    const End to = resolve(action.to);
    if (!from.known || !to.known) {
      return;
    }
    const auto ink = take_regions(action.region_ids, "connection");
    if (!ink) {
      return;
    }
    // The stroke's two ends, the first one nearer the `from` object. A straight one runs along the
    // longer side of its ink; a bent one follows the stroke as drawn.
    const Point middle = centre(*ink);
    Point start = ink->width >= ink->height ? Point{ink->x, middle.y} : Point{middle.x, ink->y};
    Point end = ink->width >= ink->height ? Point{ink->x + ink->width, middle.y} : Point{middle.x, ink->y + ink->height};
    Drawn drawn = action.route == ConnectionRoute::straight ? Drawn{} : drawn_stroke(largest_region(action.region_ids));
    if (drawn.points.size() >= 2) {
      start = drawn.points.front();
      end = drawn.points.back();
    }
    const bool reversed = from.object != nullptr ? nearer(end, start, *from.object)
                                                 : to.object != nullptr && nearer(start, end, *to.object);
    if (reversed) {
      std::swap(start, end);
      std::ranges::reverse(drawn.points);
    }
    const auto attached = [](const BoardObject* object) {
      return object != nullptr ? std::optional<ObjectId>(id_of(*object)) : std::nullopt;
    };
    std::vector<Point> points;
    switch (action.route) {
      case ConnectionRoute::straight:
        points = {from.object != nullptr ? edge_toward(*from.object, start) : start,
                  to.object != nullptr ? edge_toward(*to.object, end) : end};
        break;
      case ConnectionRoute::elbow: points = elbow(start, end, drawn, from.object, to.object); break;
      case ConnectionRoute::curved: points = curve(start, end, drawn, from.object, to.object); break;
    }
    plan_.ops.emplace_back(CreateConnectionOp{Connection{
        .id = ConnectionId{"c" + std::to_string(next_connection_++)},
        .kind = action.kind,
        .from = attached(from.object),
        .to = attached(to.object),
        .points = std::move(points),
        .route = action.route,
    }});
  }

  Plan finish() { return std::move(plan_); }

 private:
  void skip(std::string reason) { plan_.skipped.push_back(std::move(reason)); }

  /**
   * A triangle, pentagon, hexagon or star takes its box and turn from its ink, when the sketch
   * recogniser reads the ink as that kind too; otherwise it stays upright in the ink's box.
   */
  void turn_as_drawn(ShapeObject& shape, const ink::Region& region) const {
    const sketch::Kind kind = polygon_kind(shape.kind);
    const auto bitmap = bitmap_of(region);
    if (kind == sketch::Kind::unknown || !bitmap) {
      return;
    }
    const auto read = sketch::Recogniser{}.recognise(*bitmap);
    if (read.kind != kind) {
      return;
    }
    shape.box = {.x = region.box.x + read.centre.x - read.width / 2, .y = region.box.y + read.centre.y - read.height / 2,
                 .width = read.width, .height = read.height};
    shape.rotation = read.rotation_degrees;
  }

  /** Of the named regions, all known, the one with the most ink: a connection's stroke rather than a stray barb. */
  const ink::Region& largest_region(const std::vector<RegionId>& ids) const {
    const ink::Region* largest = regions_.at(ids.front().value);
    for (const auto& id : ids) {
      const ink::Region* region = regions_.at(id.value);
      if (region->pixel_count > largest->pixel_count) {
        largest = region;
      }
    }
    return *largest;
  }

  /**
   * An elbow from `start` to `end` whose legs run across and down the page, turning a right angle at
   * each corner. A joined end leaves from the middle of the object's side that faces its first leg.
   * The legs run as drawn when the ink reads as an elbow; otherwise there are three, starting along
   * the longer way between the joined objects' centres (or the free ends).
   */
  static std::vector<Point> elbow(const Point& start, const Point& end, const Drawn& drawn, const BoardObject* from,
                                  const BoardObject* to) {
    const bool as_drawn = drawn.kind == sketch::Kind::elbow && drawn.points.size() >= 3;
    const auto& p = drawn.points;
    const Point from_anchor = as_drawn || from == nullptr ? start : centre(box_of(*from));
    const Point to_anchor = as_drawn || to == nullptr ? end : centre(box_of(*to));
    const bool first_across = as_drawn ? runs_across(p[0], p[1]) : runs_across(from_anchor, to_anchor);
    const bool last_across = as_drawn ? runs_across(p[p.size() - 2], p.back()) : first_across;
    const Point a = from != nullptr ? side_toward(*from, first_across, from_anchor, as_drawn ? p[1] : to_anchor) : start;
    const Point b = to != nullptr ? side_toward(*to, last_across, to_anchor, as_drawn ? p[p.size() - 2] : from_anchor) : end;
    std::vector<Point> points{a};
    if (first_across != last_across) {
      points.push_back(first_across ? Point{b.x, a.y} : Point{a.x, b.y});
    } else if (first_across) {
      const double turn_x = as_drawn && p.size() >= 4 ? (p[1].x + p[2].x) / 2 : (a.x + b.x) / 2;
      points.push_back({turn_x, a.y});
      points.push_back({turn_x, b.y});
    } else {
      const double turn_y = as_drawn && p.size() >= 4 ? (p[1].y + p[2].y) / 2 : (a.y + b.y) / 2;
      points.push_back({a.x, turn_y});
      points.push_back({b.x, turn_y});
    }
    points.push_back(b);
    // Ends level with each other leave corners on top of one another.
    const auto repeats = std::ranges::unique(points, [](const Point& x, const Point& y) { return distance(x, y) < 0.5; });
    points.erase(repeats.begin(), repeats.end());
    if (points.size() < 2) {
      points = {a, b};
    }
    return points;
  }

  /** A curve through the points drawn along the stroke, with joined ends on the objects' outlines. */
  static std::vector<Point> curve(const Point& start, const Point& end, const Drawn& drawn, const BoardObject* from,
                                  const BoardObject* to) {
    std::vector<Point> points = drawn.points.size() >= 2 ? drawn.points : std::vector<Point>{start, end};
    const Point second = points[1];
    const Point second_last = points[points.size() - 2];
    if (from != nullptr) {
      points.front() = edge_toward(*from, second);
    }
    if (to != nullptr) {
      points.back() = edge_toward(*to, second_last);
    }
    return points;
  }

  /** The bounds of the action's regions, which are then used up; empty, with the reason noted, if any isn't free. */
  std::optional<Box> take_regions(const std::vector<RegionId>& ids, std::string_view action) {
    if (ids.empty()) {
      skip(std::string(action) + ": names no region");
      return std::nullopt;
    }
    for (const auto& id : ids) {
      if (!regions_.contains(id.value)) {
        skip(std::string(action) + ": region " + id.value + " is not new ink in this frame");
        return std::nullopt;
      }
      if (used_.contains(id.value)) {
        skip(std::string(action) + ": region " + id.value + " is already used by another action");
        return std::nullopt;
      }
    }
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
      const auto& box = regions_.at(ids[i].value)->box;
      used_.insert(ids[i].value);
      left = i == 0 ? box.x : std::min(left, box.x);
      top = i == 0 ? box.y : std::min(top, box.y);
      right = i == 0 ? box.right() : std::max(right, box.right());
      bottom = i == 0 ? box.bottom() : std::max(bottom, box.bottom());
    }
    return Box{.x = static_cast<double>(left), .y = static_cast<double>(top), .width = static_cast<double>(right - left),
               .height = static_cast<double>(bottom - top)};
  }

  End resolve(const std::optional<ConnectionEnd>& end) {
    if (!end) {
      return {};
    }
    return std::visit(
        Overloaded{
            [this](const ObjectEnd& named) -> End {
              const auto found = std::ranges::find(objects_, named.object_id.value,
                                                   [](const BoardObject& object) { return id_of(object).value; });
              if (found == objects_.end()) {
                skip("connection: object " + named.object_id.value + " is not on the board");
                return {.known = false, .object = nullptr};
              }
              return {.known = true, .object = &*found};
            },
            [this](const RegionEnd& named) -> End {
              if (!regions_.contains(named.region_id.value)) {
                skip("connection: region " + named.region_id.value + " is not new ink in this frame");
                return {.known = false, .object = nullptr};
              }
              // A region that became no object, such as the connection's own ink, leaves the end free.
              const auto made = object_of_region_.find(named.region_id.value);
              if (made == object_of_region_.end()) {
                return {};
              }
              const auto object = std::ranges::find(objects_, made->second,
                                                    [](const BoardObject& candidate) { return id_of(candidate).value; });
              return {.known = true, .object = &*object};
            },
        },
        *end);
  }

  ShapeObject* innermost_shape_around(const Point& point) {
    ShapeObject* innermost = nullptr;
    for (auto& object : objects_) {
      auto* shape = std::get_if<ShapeObject>(&object);
      if (shape != nullptr && contains(shape->box, point) &&
          (innermost == nullptr || shape->box.width * shape->box.height < innermost->box.width * innermost->box.height)) {
        innermost = shape;
      }
    }
    return innermost;
  }

  ObjectId new_object_id() { return ObjectId{"o" + std::to_string(next_object_++)}; }

  void create(BoardObject object) {
    std::visit([this](const auto& alternative) { remember_regions(alternative.region_ids, alternative.id); }, object);
    plan_.ops.emplace_back(CreateObjectOp{object});
    objects_.push_back(std::move(object));
  }

  void remember_regions(const std::vector<RegionId>& ids, const ObjectId& object) {
    for (const auto& id : ids) {
      object_of_region_[id.value] = object.value;
    }
  }

  /** Folds the shape's new text and regions into the op that creates or already updates it, or adds an update. */
  void record_update(const ShapeObject& shape) {
    for (auto& op : plan_.ops) {
      if (auto* create = std::get_if<CreateObjectOp>(&op); create != nullptr && id_of(create->object).value == shape.id.value) {
        create->object = shape;
        return;
      }
      if (auto* update = std::get_if<UpdateObjectOp>(&op); update != nullptr && update->id.value == shape.id.value) {
        update->changes.text = shape.text;
        update->changes.region_ids = shape.region_ids;
        return;
      }
    }
    plan_.ops.emplace_back(UpdateObjectOp{
        .id = shape.id, .changes = {.box = std::nullopt, .text = shape.text, .region_ids = shape.region_ids}});
  }

  std::vector<BoardObject> objects_;
  int next_object_;
  int next_connection_;
  std::map<std::string, const ink::Region*, std::less<>> regions_;
  std::set<std::string, std::less<>> used_;
  /** The object each region of this answer went into, for connections that name a region. */
  std::map<std::string, std::string, std::less<>> object_of_region_;
  Plan plan_;
};

}  // namespace

Plan ActionPlanner::plan(std::span<const AiAction> actions, std::span<const ink::Region> regions, const Board& board) const {
  Planning planning(regions, board);
  // Shapes first, so text written in a new shape finds it; connections last, so their ends find every new object.
  for (const auto& action : actions) {
    if (const auto* shape = std::get_if<ShapeAction>(&action)) {
      planning.shape(*shape);
    }
  }
  for (const auto& action : actions) {
    if (const auto* text = std::get_if<TextAction>(&action)) {
      planning.text(*text);
    } else if (const auto* ink = std::get_if<UncertainInkAction>(&action)) {
      planning.uncertain_ink(*ink);
    }
  }
  for (const auto& action : actions) {
    if (const auto* connection = std::get_if<ConnectionAction>(&action)) {
      planning.connection(*connection);
    }
  }
  return planning.finish();
}

}  // namespace inkcast::board
