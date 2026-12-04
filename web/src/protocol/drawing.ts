/*
 * Collected drawings and their labels, as protocol/drawings.md describes them. Hand-written to match
 * the server's C++ types; the guards below are checked against protocol/examples/drawing/ in a test.
 * A drawing with any other field is refused, so no reading of it can ride along.
 */
import { arrayOf, isInteger, isNumber, isString, literal, nullable, objectOf, objectWithOptional, oneOf } from "./guards";
import type { Guard } from "./guards";

/** Every label a drawing may have, in the order the labelling page shows them. */
export const labelNames = [
  "rectangle",
  "ellipse",
  "diamond",
  "triangle",
  "pentagon",
  "hexagon",
  "star",
  "line",
  "arrow",
  "curved-connector",
  "elbow-connector",
  "writing",
  "other",
  "not-one-drawing",
] as const;

export type LabelName = (typeof labelNames)[number];

export const isLabelName: Guard<LabelName> = oneOf(...labelNames);

export type PixelBox = { x: number; y: number; width: number; height: number };

export type Stroke = { closed: boolean; points: [number, number][] };

export type Drawing = {
  format: "inkcast-drawing";
  version: 1;
  id: string;
  savedAt: string;
  page: { width: number; height: number };
  region: number;
  box: PixelBox;
  insideOf: number | null;
  photo: string;
  photoBox: PixelBox;
  ink: string;
  strokeWidth: number;
  strokes: Stroke[];
};

export type Label = {
  format: "inkcast-label";
  version: 1;
  drawing: string;
  label: LabelName;
  labelledAt: string;
  note?: string;
};

const isPixelBox: Guard<PixelBox> = objectOf({ x: isInteger, y: isInteger, width: isInteger, height: isInteger });

const isPoint: Guard<[number, number]> = (value): value is [number, number] =>
  Array.isArray(value) && value.length === 2 && value.every((coordinate) => isNumber(coordinate));

const isBoolean: Guard<boolean> = (value): value is boolean => typeof value === "boolean";

const isStroke: Guard<Stroke> = objectOf({ closed: isBoolean, points: arrayOf(isPoint) });

/** A drawing id: `<folder>/<name>`, such as `20261204-100432/0007-r12`. */
export const isDrawingId: Guard<string> = (value): value is string =>
  isString(value) && /^\d{8}-\d{6}\/\d{4,}-r\d+$/.test(value);

/** A UTC time to whole seconds, such as `2026-12-04T00:20:13Z`. */
const isUtcTime: Guard<string> = (value): value is string =>
  isString(value) && /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z$/.test(value);

export const isDrawing: Guard<Drawing> = objectOf({
  format: literal("inkcast-drawing"),
  version: (value): value is 1 => value === 1,
  id: isDrawingId,
  savedAt: isUtcTime,
  page: objectOf({ width: isInteger, height: isInteger }),
  region: isInteger,
  box: isPixelBox,
  insideOf: nullable(isInteger),
  photo: isString,
  photoBox: isPixelBox,
  ink: isString,
  strokeWidth: isNumber,
  strokes: arrayOf(isStroke),
});

export const isLabel: Guard<Label> = objectWithOptional(
  {
    format: literal("inkcast-label"),
    version: (value): value is 1 => value === 1,
    drawing: isDrawingId,
    label: isLabelName,
    labelledAt: isUtcTime,
  },
  { note: isString },
);

export type ListedDrawing = { id: string; label: LabelName | null };

/** What `GET /api/drawings` answers. */
export const isDrawingList: Guard<{ drawings: ListedDrawing[] }> = objectOf({
  drawings: arrayOf(objectOf({ id: isDrawingId, label: nullable(isLabelName) })),
});
