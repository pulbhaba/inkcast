#include "board/action_planner.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <variant>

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

/** Where a ray from the object's centre toward `target` crosses the object's outline. */
Point edge_toward(const BoardObject& object, const Point& target) {
  const Box box = box_of(object);
  const Point middle = centre(box);
  const double dx = target.x - middle.x;
  const double dy = target.y - middle.y;
  const double half_width = box.width / 2;
  const double half_height = box.height / 2;
  if (half_width <= 0 || half_height <= 0 || (dx == 0 && dy == 0)) {
    return middle;
  }
  const double across = std::abs(dx) / half_width;
  const double down = std::abs(dy) / half_height;
  const auto* shape = std::get_if<ShapeObject>(&object);
  const ShapeKind kind = shape != nullptr ? shape->kind : ShapeKind::rectangle;
  double reach = 0;  // the fraction of (dx, dy) at which the ray meets the outline
  switch (kind) {
    case ShapeKind::rectangle: reach = 1 / std::max(across, down); break;
    case ShapeKind::ellipse: reach = 1 / std::hypot(across, down); break;
    case ShapeKind::diamond: reach = 1 / (across + down); break;
  }
  return {middle.x + dx * reach, middle.y + dy * reach};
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
      regions_.emplace(std::to_string(region.number), region.box);
    }
  }

  void shape(const ShapeAction& action) {
    const auto box = take_regions(action.region_ids, "shape");
    if (!box) {
      return;
    }
    // An ellipse is the one inscribed in the box, so the bounds fit both kinds.
    create(ShapeObject{.id = new_object_id(), .kind = action.kind, .box = *box, .text = action.text, .region_ids = action.region_ids});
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
    // The stroke's two ends, along the longer side of its ink, the first one nearer the `from` object.
    const Point middle = centre(*ink);
    Point start = ink->width >= ink->height ? Point{ink->x, middle.y} : Point{middle.x, ink->y};
    Point end = ink->width >= ink->height ? Point{ink->x + ink->width, middle.y} : Point{middle.x, ink->y + ink->height};
    const bool reversed = from.object != nullptr ? nearer(end, start, *from.object)
                                                 : to.object != nullptr && nearer(start, end, *to.object);
    if (reversed) {
      std::swap(start, end);
    }
    const auto attached = [](const BoardObject* object) {
      return object != nullptr ? std::optional<ObjectId>(id_of(*object)) : std::nullopt;
    };
    plan_.ops.emplace_back(CreateConnectionOp{Connection{
        .id = ConnectionId{"c" + std::to_string(next_connection_++)},
        .kind = action.kind,
        .from = attached(from.object),
        .to = attached(to.object),
        .points = {from.object != nullptr ? edge_toward(*from.object, start) : start,
                   to.object != nullptr ? edge_toward(*to.object, end) : end},
    }});
  }

  Plan finish() { return std::move(plan_); }

 private:
  void skip(std::string reason) { plan_.skipped.push_back(std::move(reason)); }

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
      const auto& box = regions_.at(ids[i].value);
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
  std::map<std::string, image::PixelBox, std::less<>> regions_;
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
