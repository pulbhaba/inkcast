#include <array>
#include <string_view>

#include "protocol/json.hpp"
#include "protocol/json_codec.hpp"

namespace inkcast::protocol {

// Phone messages

void to_json(Json& json, const HelloMessage& message) { json = Json{{"pairingToken", message.pairing_token}}; }
void from_json(const Json& json, HelloMessage& message) {
  message = read_object(json, "hello", [](ObjectReader& r) { return HelloMessage{.pairing_token = r.text("pairingToken")}; });
}

void to_json(Json& json, const FrameHeader& header) { json = Json{{"seq", header.seq}, {"capturedAt", header.captured_at}}; }
void from_json(const Json& json, FrameHeader& header) {
  header = read_object(json, "frame", [](ObjectReader& r) {
    return FrameHeader{.seq = r.integer("seq", 0), .captured_at = r.integer("capturedAt", 0)};
  });
}

void to_json(Json& json, const HeartbeatMessage& message) { json = Json{{"sentAt", message.sent_at}}; }
void from_json(const Json& json, HeartbeatMessage& message) {
  message = read_object(json, "heartbeat", [](ObjectReader& r) { return HeartbeatMessage{.sent_at = r.integer("sentAt", 0)}; });
}

// Browser messages

void to_json(Json& json, const InitialStateMessage& message) { json = Json{{"board", message.board}}; }
void from_json(const Json& json, InitialStateMessage& message) {
  message = read_object(json, "initialState", [](ObjectReader& r) { return InitialStateMessage{.board = r.get<Board>("board")}; });
}

void to_json(Json& json, const PatchMessage& message) { json = Json{{"revision", message.revision}, {"ops", message.ops}}; }
void from_json(const Json& json, PatchMessage& message) {
  message = read_object(json, "patch", [](ObjectReader& r) {
    return PatchMessage{.revision = r.integer("revision", 1), .ops = r.list<BoardOp>("ops", 1)};
  });
}

constexpr std::string_view enum_name(PhoneState state) {
  switch (state) {
    case PhoneState::waiting_for_phone: return "waitingForPhone";
    case PhoneState::connected: return "connected";
    case PhoneState::disconnected: return "disconnected";
  }
  return {};
}
constexpr std::array phone_states{PhoneState::waiting_for_phone, PhoneState::connected, PhoneState::disconnected};
void to_json(Json& json, const PhoneState& state) { json = enum_name(state); }
void from_json(const Json& json, PhoneState& state) { state = enum_from_json(json, phone_states, "phone state"); }

constexpr std::string_view enum_name(Stage stage) {
  switch (stage) {
    case Stage::idle: return "idle";
    case Stage::processing_image: return "processingImage";
    case Stage::interpreting: return "interpreting";
  }
  return {};
}
constexpr std::array stages{Stage::idle, Stage::processing_image, Stage::interpreting};
void to_json(Json& json, const Stage& stage) { json = enum_name(stage); }
void from_json(const Json& json, Stage& stage) { stage = enum_from_json(json, stages, "stage"); }

void to_json(Json& json, const Timings& timings) {
  json = Json{{"captureToServerMs", nullable_json(timings.capture_to_server_ms)},
              {"imageProcessingMs", nullable_json(timings.image_processing_ms)},
              {"interpretingMs", nullable_json(timings.interpreting_ms)}};
}
void from_json(const Json& json, Timings& timings) {
  timings = read_object(json, "timings", [](ObjectReader& r) {
    return Timings{.capture_to_server_ms = r.nullable<double>("captureToServerMs"),
                   .image_processing_ms = r.nullable<double>("imageProcessingMs"),
                   .interpreting_ms = r.nullable<double>("interpretingMs")};
  });
}

void to_json(Json& json, const StatusMessage& message) {
  json = Json{{"phone", message.phone}, {"stage", message.stage}, {"timings", message.timings}};
}
void from_json(const Json& json, StatusMessage& message) {
  message = read_object(json, "status", [](ObjectReader& r) {
    return StatusMessage{.phone = r.get<PhoneState>("phone"), .stage = r.get<Stage>("stage"), .timings = r.get<Timings>("timings")};
  });
}

void to_json(Json& json, const WarningMessage& message) { json = Json{{"message", message.message}}; }
void from_json(const Json& json, WarningMessage& message) {
  message = read_object(json, "warning", [](ObjectReader& r) { return WarningMessage{.message = r.text("message")}; });
}

// Viewer messages, which carry nothing but their type

void to_json(Json& json, const RequestStateMessage&) { json = Json::object(); }
void from_json(const Json& json, RequestStateMessage& message) {
  message = read_object(json, "requestState", [](ObjectReader&) { return RequestStateMessage{}; });
}

void to_json(Json& json, const ClearMessage&) { json = Json::object(); }
void from_json(const Json& json, ClearMessage& message) {
  message = read_object(json, "clear", [](ObjectReader&) { return ClearMessage{}; });
}

// AI actions

void to_json(Json& json, const RegionEnd& end) { json = Json{{"regionId", end.region_id}}; }
void from_json(const Json& json, RegionEnd& end) {
  end = read_object(json, "region end", [](ObjectReader& r) { return RegionEnd{.region_id = r.get<RegionId>("regionId")}; });
}

void to_json(Json& json, const ObjectEnd& end) { json = Json{{"objectId", end.object_id}}; }
void from_json(const Json& json, ObjectEnd& end) {
  end = read_object(json, "object end", [](ObjectReader& r) { return ObjectEnd{.object_id = r.get<ObjectId>("objectId")}; });
}

void to_json(Json& json, const ShapeAction& action) {
  json = Json{{"regionIds", action.region_ids}, {"kind", action.kind}, {"text", nullable_json(action.text)}};
}
void from_json(const Json& json, ShapeAction& action) {
  action = read_object(json, "shape action", [](ObjectReader& r) {
    return ShapeAction{.region_ids = r.list<RegionId>("regionIds", 1), .kind = r.get<ShapeKind>("kind"),
                       .text = r.nullable<std::string>("text")};
  });
}

void to_json(Json& json, const TextAction& action) { json = Json{{"regionIds", action.region_ids}, {"text", action.text}}; }
void from_json(const Json& json, TextAction& action) {
  action = read_object(json, "text action", [](ObjectReader& r) {
    return TextAction{.region_ids = r.list<RegionId>("regionIds", 1), .text = r.text("text")};
  });
}

// A model's answer always names the route, as its schema requires; one read without it is straight.
void to_json(Json& json, const ConnectionAction& action) {
  json = Json{{"regionIds", action.region_ids}, {"kind", action.kind}, {"from", nullable_json(action.from)},
              {"to", nullable_json(action.to)}, {"route", action.route}};
}
void from_json(const Json& json, ConnectionAction& action) {
  action = read_object(json, "connection action", [](ObjectReader& r) {
    return ConnectionAction{.region_ids = r.list<RegionId>("regionIds", 1), .kind = r.get<ConnectionKind>("kind"),
                            .from = r.nullable<ConnectionEnd>("from"), .to = r.nullable<ConnectionEnd>("to"),
                            .route = r.optional<ConnectionRoute>("route").value_or(ConnectionRoute::straight)};
  });
}

void to_json(Json& json, const UncertainInkAction& action) { json = Json{{"regionIds", action.region_ids}}; }
void from_json(const Json& json, UncertainInkAction& action) {
  action = read_object(json, "uncertainInk action",
                       [](ObjectReader& r) { return UncertainInkAction{.region_ids = r.list<RegionId>("regionIds", 1)}; });
}

// Public entry points

template <TopLevelMessage Message>
ParseResult<Message> parse(std::string_view json) {
  try {
    return ParseResult<Message>(std::in_place_index<0>, Json::parse(json).get<Message>());
  } catch (const Json::exception& error) {
    return ParseError{error.what()};
  } catch (const ProtocolError& error) {
    return ParseError{error.what()};
  }
}

template <TopLevelMessage Message>
std::string serialise(const Message& message) {
  return Json(message).dump();
}

template ParseResult<PhoneMessage> parse<PhoneMessage>(std::string_view);
template ParseResult<BrowserMessage> parse<BrowserMessage>(std::string_view);
template ParseResult<ViewerMessage> parse<ViewerMessage>(std::string_view);
template ParseResult<BoardOp> parse<BoardOp>(std::string_view);
template ParseResult<AiAction> parse<AiAction>(std::string_view);
template std::string serialise<PhoneMessage>(const PhoneMessage&);
template std::string serialise<BrowserMessage>(const BrowserMessage&);
template std::string serialise<ViewerMessage>(const ViewerMessage&);
template std::string serialise<BoardOp>(const BoardOp&);
template std::string serialise<AiAction>(const AiAction&);

}  // namespace inkcast::protocol
