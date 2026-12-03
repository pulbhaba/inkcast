#include "board/board_store.hpp"

#include <algorithm>
#include <utility>
#include <variant>

#include "util/overloaded.hpp"

namespace inkcast::board {

using namespace protocol;

namespace {

void update(BoardObject& object, const BoardObjectChanges& changes) {
  std::visit(Overloaded{
                 [&changes](ShapeObject& shape) {
                   if (changes.text) {
                     shape.text = changes.text;
                   }
                 },
                 [&changes](TextObject& text) {
                   if (changes.text) {
                     text.text = *changes.text;
                   }
                 },
                 [](InkObject&) {},  // ink has no text
             },
             object);
  std::visit(
      [&changes](auto& alternative) {
        if (changes.box) {
          alternative.box = *changes.box;
        }
        if (changes.region_ids) {
          alternative.region_ids = *changes.region_ids;
        }
      },
      object);
}

}  // namespace

PatchMessage BoardStore::apply(std::vector<BoardOp> ops) {
  for (const auto& op : ops) {
    std::visit(Overloaded{
                   [this](const CreateObjectOp& create) { board_.objects.push_back(create.object); },
                   [this](const UpdateObjectOp& change) {
                     const auto object = std::ranges::find_if(board_.objects, [&change](const BoardObject& candidate) {
                       return std::visit([&change](const auto& alternative) { return alternative.id.value == change.id.value; },
                                         candidate);
                     });
                     if (object != board_.objects.end()) {
                       update(*object, change.changes);
                     }
                   },
                   [this](const CreateConnectionOp& create) { board_.connections.push_back(create.connection); },
               },
               op);
  }
  return PatchMessage{.revision = ++board_.revision, .ops = std::move(ops)};
}

const Board& BoardStore::reset() {
  board_ = Board{.revision = board_.revision + 1, .objects = {}, .connections = {}};
  return board_;
}

}  // namespace inkcast::board
