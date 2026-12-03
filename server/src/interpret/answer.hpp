#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "interpret/vision_interpreter.hpp"
#include "protocol/ai_action.hpp"

namespace inkcast::interpret {

/** The instructions every model gets, whichever provider serves it. */
extern const std::string_view system_prompt;

/**
 * The answer's JSON schema: an object with an `actions` list matching the protocol's AiAction JSON.
 * Its properties keep their order, with each action's `type` first: strict structured output makes a
 * model write keys in schema order, and one made to write `regionIds` before saying what the ink is
 * tends to settle for `uncertainInk`.
 * Every object lists all its properties as required and allows no others, and every enum has a type,
 * as the strict structured-output modes of Anthropic and OpenAI need. It has no length or count
 * limits, which those modes don't support; the protocol parser checks them.
 */
[[nodiscard]] nlohmann::ordered_json answer_schema();

/** The text sent beside the marked image: the regions' boxes and the board before this frame. */
[[nodiscard]] std::string describe_frame(const InterpretInput& input);

/** Standard base64 without line breaks, as the APIs want image data. */
[[nodiscard]] std::string base64(const image::Bytes& bytes);

/**
 * The actions in a model's answer text. `model_name` names the model in error messages. A ```json
 * fence around the answer is allowed, since some models add one. An action that breaks the protocol
 * (an empty text, an unknown kind) becomes `uncertainInk` for its regions, so one slip doesn't lose
 * the whole frame. Throws `InterpretError` when the answer isn't an object with an `actions` list.
 */
[[nodiscard]] std::vector<protocol::AiAction> parse_answer(std::string_view text, std::string_view model_name);

}  // namespace inkcast::interpret
