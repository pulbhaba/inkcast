#include "interpret/null_interpreter.hpp"

#include <string>

namespace inkcast::interpret {

std::vector<protocol::AiAction> NullInterpreter::interpret(const InterpretInput& input) {
  std::vector<protocol::AiAction> actions;
  for (const auto& region : input.regions) {
    actions.emplace_back(protocol::UncertainInkAction{.region_ids = {protocol::RegionId{std::to_string(region.number)}}});
  }
  return actions;
}

}  // namespace inkcast::interpret
