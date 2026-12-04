#include <variant>
#include <vector>

#include <doctest/doctest.h>

#include "board/board_store.hpp"

namespace {

using namespace inkcast::protocol;
using inkcast::board::BoardStore;

CreateObjectOp ink_object(const char* id) {
  return CreateObjectOp{InkObject{.id = ObjectId{id}, .box = {0, 0, 10, 10}, .region_ids = {RegionId{"1"}}}};
}

}  // namespace

TEST_CASE("each patch raises the revision by one and changes the board") {
  BoardStore store;
  CHECK(store.current().revision == 0);

  const auto first = store.apply({CreateObjectOp{ShapeObject{.id = ObjectId{"o1"}, .kind = ShapeKind::rectangle, .box = {1, 2, 3, 4},
                                                             .text = std::nullopt, .region_ids = {RegionId{"1"}}, .rotation = 0}},
                                  ink_object("o2")});
  CHECK(first.revision == 1);
  CHECK(first.ops.size() == 2);

  const auto second = store.apply({UpdateObjectOp{.id = ObjectId{"o1"}, .changes = {.box = std::nullopt, .text = "DB",
                                                                                      .region_ids = std::nullopt}},
                                   CreateConnectionOp{Connection{.id = ConnectionId{"c1"}, .kind = ConnectionKind::arrow,
                                                                 .from = ObjectId{"o1"}, .to = ObjectId{"o2"},
                                                                 .points = {{0, 0}, {5, 5}}, .route = ConnectionRoute::straight}}});
  CHECK(second.revision == 2);
  const auto& board = store.current();
  CHECK(board.revision == 2);
  REQUIRE(board.objects.size() == 2);
  CHECK(std::get<ShapeObject>(board.objects[0]).text == "DB");
  CHECK(std::get<ShapeObject>(board.objects[0]).box.width == 3);
  CHECK(board.connections.size() == 1);
}

TEST_CASE("a reset empties the board and the revision keeps counting up") {
  BoardStore store;
  store.apply({ink_object("o1")});
  const auto& empty = store.reset();
  CHECK(empty.revision == 2);
  CHECK(empty.objects.empty());
  CHECK(store.apply({ink_object("o1")}).revision == 3);
}
