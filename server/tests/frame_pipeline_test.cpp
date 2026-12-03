#include <variant>
#include <vector>

#include <doctest/doctest.h>

#include "fixtures.hpp"
#include "interpret/local_interpreter.hpp"
#include "interpret/null_interpreter.hpp"
#include "session/frame_pipeline.hpp"

namespace {

using namespace inkcast;
using inkcast::test::fixture_jpeg;

class FailingInterpreter : public interpret::VisionInterpreter {
 public:
  std::vector<protocol::AiAction> interpret(const interpret::InterpretInput&) override {
    throw interpret::InterpretError("timed out");
  }
};

}  // namespace

TEST_CASE("the pipeline asks about new ink only, and then remembers the page") {
  const session::FramePipeline pipeline;
  interpret::NullInterpreter interpreter;
  int asked = 0;
  const auto count_asks = [&asked](double) { ++asked; };

  const auto clean = pipeline.run(fixture_jpeg("01-clean.jpg"), {}, {}, interpreter, count_asks);
  CHECK(std::holds_alternative<session::Skipped>(clean.outcome));
  REQUIRE(clean.memory.has_value());
  CHECK(asked == 0);

  const auto drawn = pipeline.run(fixture_jpeg("03-rectangle.jpg"), *clean.memory, {}, interpreter, count_asks);
  REQUIRE(std::holds_alternative<session::Planned>(drawn.outcome));
  const auto& planned = std::get<session::Planned>(drawn.outcome);
  REQUIRE(planned.plan.ops.size() == 1);
  CHECK(std::holds_alternative<protocol::InkObject>(std::get<protocol::CreateObjectOp>(planned.plan.ops[0]).object));
  CHECK_FALSE(planned.marked_jpeg.empty());
  CHECK(asked == 1);
  CHECK(drawn.interpreting_ms.has_value());
  REQUIRE(drawn.memory.has_value());
  CHECK(drawn.memory->known.size() == 1);
}

TEST_CASE("without a model a drawn rectangle becomes a rectangle, and the handwriting in it stays ink") {
  const session::FramePipeline pipeline;
  interpret::LocalInterpreter interpreter;
  const auto clean = pipeline.run(fixture_jpeg("01-clean.jpg"), {}, {}, interpreter, {});
  REQUIRE(clean.memory.has_value());

  const auto drawn = pipeline.run(fixture_jpeg("03-rectangle.jpg"), *clean.memory, {}, interpreter, {});
  REQUIRE(std::holds_alternative<session::Planned>(drawn.outcome));
  const auto& rectangle = std::get<session::Planned>(drawn.outcome).plan.ops;
  REQUIRE(rectangle.size() == 1);
  const auto* shape = std::get_if<protocol::ShapeObject>(&std::get<protocol::CreateObjectOp>(rectangle[0]).object);
  REQUIRE(shape != nullptr);
  CHECK(shape->kind == protocol::ShapeKind::rectangle);
  CHECK_FALSE(shape->text.has_value());

  protocol::Board board;
  board.objects.emplace_back(*shape);
  REQUIRE(drawn.memory.has_value());
  const auto labelled = pipeline.run(fixture_jpeg("04-label.jpg"), *drawn.memory, board, interpreter, {});
  REQUIRE(std::holds_alternative<session::Planned>(labelled.outcome));
  const auto& label = std::get<session::Planned>(labelled.outcome).plan.ops;
  REQUIRE(label.size() == 1);
  CHECK(std::holds_alternative<protocol::InkObject>(std::get<protocol::CreateObjectOp>(label[0]).object));
}

TEST_CASE("a frame the model can't answer, or that isn't a JPEG, leaves the memory as it was") {
  const session::FramePipeline pipeline;
  FailingInterpreter failing;
  const auto failed = pipeline.run(fixture_jpeg("03-rectangle.jpg"), {}, {}, failing, {});
  CHECK(std::holds_alternative<session::InterpretFailed>(failed.outcome));
  CHECK_FALSE(failed.memory.has_value());

  const std::vector<std::uint8_t> not_a_jpeg{1, 2, 3};
  const auto unreadable = pipeline.run(not_a_jpeg, {}, {}, failing, {});
  CHECK(std::holds_alternative<session::Unreadable>(unreadable.outcome));
  CHECK_FALSE(unreadable.memory.has_value());
}
