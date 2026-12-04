/*
 * Messages the server sends to the browser. Hand-written to match the server's C++ types in
 * server/src/protocol/; the guards below are checked against protocol/examples/ in a test.
 */
import {
  anyOf,
  arrayOf,
  isInteger,
  isNumber,
  isString,
  literal,
  nullable,
  objectOf,
  objectWithOptional,
  oneOf,
  partialObjectOf,
} from "./guards";
import type { Guard } from "./guards";

export type Point = { x: number; y: number };
export type Box = { x: number; y: number; width: number; height: number };

export type ShapeKind = "rectangle" | "ellipse" | "diamond" | "triangle" | "pentagon" | "hexagon" | "star";
/** `box` is the shape before it is turned; `rotation` turns it clockwise about the box's centre, in degrees, and is left out when 0. */
export type ShapeObject = { id: string; kind: ShapeKind; box: Box; text: string | null; regionIds: string[]; rotation?: number };
export type TextObject = { id: string; kind: "text"; box: Box; text: string; regionIds: string[] };
export type InkObject = { id: string; kind: "ink"; box: Box; regionIds: string[] };
export type BoardObject = ShapeObject | TextObject | InkObject;

/** How a connection runs through its points; left out, it is straight. */
export type ConnectionRoute = "straight" | "curved" | "elbow";

export type Connection = {
  id: string;
  kind: "arrow" | "line";
  from: string | null;
  to: string | null;
  points: Point[];
  route?: ConnectionRoute;
};

export type Board = { revision: number; objects: BoardObject[]; connections: Connection[] };

export type BoardObjectChanges = { box?: Box; text?: string; regionIds?: string[] };

export type BoardOp =
  | { type: "createObject"; object: BoardObject }
  | { type: "updateObject"; id: string; changes: BoardObjectChanges }
  | { type: "createConnection"; connection: Connection };

export type PhoneState = "waitingForPhone" | "connected" | "disconnected";
export type Stage = "idle" | "processingImage" | "interpreting";
export type Timings = {
  captureToServerMs: number | null;
  imageProcessingMs: number | null;
  interpretingMs: number | null;
};

export type BrowserMessage =
  | { type: "initialState"; board: Board }
  | { type: "patch"; revision: number; ops: BoardOp[] }
  | { type: "status"; phone: PhoneState; stage: Stage; timings: Timings }
  | { type: "warning"; message: string };

const isPoint: Guard<Point> = objectOf({ x: isNumber, y: isNumber });
const isBox: Guard<Box> = objectOf({ x: isNumber, y: isNumber, width: isNumber, height: isNumber });
const isRegionIds = arrayOf(isString);

const isBoardObject: Guard<BoardObject> = anyOf<BoardObject>(
  objectWithOptional(
    {
      id: isString,
      kind: oneOf("rectangle", "ellipse", "diamond", "triangle", "pentagon", "hexagon", "star"),
      box: isBox,
      text: nullable(isString),
      regionIds: isRegionIds,
    },
    { rotation: isNumber },
  ),
  objectOf({ id: isString, kind: literal("text"), box: isBox, text: isString, regionIds: isRegionIds }),
  objectOf({ id: isString, kind: literal("ink"), box: isBox, regionIds: isRegionIds }),
);

const isConnection: Guard<Connection> = objectWithOptional(
  {
    id: isString,
    kind: oneOf("arrow", "line"),
    from: nullable(isString),
    to: nullable(isString),
    points: arrayOf(isPoint),
  },
  { route: oneOf("straight", "curved", "elbow") },
);

const isBoardOp: Guard<BoardOp> = anyOf<BoardOp>(
  objectOf({ type: literal("createObject"), object: isBoardObject }),
  objectOf({
    type: literal("updateObject"),
    id: isString,
    changes: partialObjectOf({ box: isBox, text: isString, regionIds: isRegionIds }),
  }),
  objectOf({ type: literal("createConnection"), connection: isConnection }),
);

const isBoard: Guard<Board> = objectOf({
  revision: isInteger,
  objects: arrayOf(isBoardObject),
  connections: arrayOf(isConnection),
});

export const isBrowserMessage: Guard<BrowserMessage> = anyOf<BrowserMessage>(
  objectOf({ type: literal("initialState"), board: isBoard }),
  objectOf({ type: literal("patch"), revision: isInteger, ops: arrayOf(isBoardOp) }),
  objectOf({
    type: literal("status"),
    phone: oneOf("waitingForPhone", "connected", "disconnected"),
    stage: oneOf("idle", "processingImage", "interpreting"),
    timings: objectOf({
      captureToServerMs: nullable(isNumber),
      imageProcessingMs: nullable(isNumber),
      interpretingMs: nullable(isNumber),
    }),
  }),
  objectOf({ type: literal("warning"), message: isString }),
);
