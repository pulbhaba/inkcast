/*
 * Turns the board into Excalidraw element skeletons, which `convertToExcalidrawElements` makes into the
 * scene. Coordinates stay in page pixels. Every element's id and seed come from the board object's id, so
 * an update redraws the same elements in the same place instead of new ones that flicker.
 */
import type { ExcalidrawElementSkeleton } from "@excalidraw/excalidraw/data/transform";
import type { FileId } from "@excalidraw/excalidraw/element/types";
import type { Board, BoardObject, Box, Connection, InkObject, ShapeObject } from "../protocol/browser-message";

/** The last accepted page, added to Excalidraw as a file; ink objects show their part of it. */
export type FrameImage = { fileId: FileId; width: number; height: number };

const inkColor = "#e8590c";

/** Clean lines: the board shows what was meant, not a sketch of it. */
const common = { roughness: 0, strokeWidth: 2 } as const;

export function toSkeletons(board: Board, frame: FrameImage | null): ExcalidrawElementSkeleton[] {
  const ids = new Set(board.objects.map((object) => object.id));
  return [
    ...board.objects.flatMap((object) => objectSkeletons(object, frame)),
    ...board.connections.flatMap((connection) => connectionSkeletons(connection, ids)),
  ];
}

/** Excalidraw brands file ids; ours are plain strings we pick, so this only tells the compiler so. */
export function toFileId(id: string): FileId {
  if (!isFileId(id)) {
    throw new Error("A file id can't be empty");
  }
  return id;
}

function isFileId(id: string): id is FileId {
  return id.length > 0;
}

function objectSkeletons(object: BoardObject, frame: FrameImage | null): ExcalidrawElementSkeleton[] {
  const placement = { id: object.id, seed: seedOf(object.id), ...object.box };
  switch (object.kind) {
    case "rectangle":
    case "ellipse":
    case "diamond": {
      if (object.text === null || object.text === "") {
        return [{ type: object.kind, ...common, ...placement }];
      }
      // The label's id goes through to Excalidraw's text element; the skeleton type leaves it out, which is why
      // the label is built apart from the literal below.
      const label = { text: object.text, id: `${object.id}:label`, fontSize: labelFontSize(object, object.text) };
      return [{ type: object.kind, ...common, ...placement, label }];
    }
    case "text":
      return [{ type: "text", ...placement, text: object.text, fontSize: textFontSize(object.box, object.text) }];
    case "ink":
      return inkSkeletons(object, frame);
  }
}

/** Ink the model wasn't sure about: the original pixels, inside a dashed outline that asks to check it. */
function inkSkeletons(object: InkObject, frame: FrameImage | null): ExcalidrawElementSkeleton[] {
  const { box } = object;
  const outline: ExcalidrawElementSkeleton = {
    type: "rectangle",
    ...common,
    id: object.id,
    seed: seedOf(object.id),
    ...box,
    strokeColor: inkColor,
    strokeStyle: "dashed",
  };
  const note: ExcalidrawElementSkeleton = {
    type: "text",
    id: `${object.id}:note`,
    x: box.x,
    y: box.y - 20,
    text: "check this",
    fontSize: 14,
    strokeColor: inkColor,
  };
  if (frame === null) {
    return [outline, note];
  }
  const image: ExcalidrawElementSkeleton = {
    type: "image",
    id: `${object.id}:image`,
    ...box,
    fileId: frame.fileId,
    status: "saved",
    crop: { ...box, naturalWidth: frame.width, naturalHeight: frame.height },
  };
  return [image, outline, note];
}

/** Connections are arrows either way, since Excalidraw only binds arrows; a line just has no arrowheads. */
function connectionSkeletons(connection: Connection, objectIds: ReadonlySet<string>): ExcalidrawElementSkeleton[] {
  const [first] = connection.points;
  if (first === undefined || connection.points.length < 2) {
    return [];
  }
  const end = (id: string | null) => (id !== null && objectIds.has(id) ? { id } : undefined);
  const start = end(connection.from);
  const finish = end(connection.to);
  return [
    {
      type: "arrow",
      ...common,
      id: connection.id,
      seed: seedOf(connection.id),
      x: first.x,
      y: first.y,
      points: connection.points.map((point) => [point.x - first.x, point.y - first.y]),
      startArrowhead: null,
      endArrowhead: connection.kind === "arrow" ? "arrow" : null,
      ...(start === undefined ? {} : { start }),
      ...(finish === undefined ? {} : { end: finish }),
    },
  ];
}

/** How much of a shape's width Excalidraw lets its label use: the middle of an ellipse or a diamond is narrower. */
const labelWidthShare: Record<ShapeObject["kind"], number> = { rectangle: 0.9, ellipse: 0.7, diamond: 0.5 };

/**
 * A label sized to its shape, so a small box on paper doesn't get a label bigger than itself, and narrow enough
 * that its longest word fits on one line instead of being broken in the middle.
 */
function labelFontSize(shape: ShapeObject, text: string): number {
  const longestWord = Math.max(...text.split(/\s+/).map((word) => word.length));
  const widthFit = (shape.box.width * labelWidthShare[shape.kind]) / (longestWord * averageCharWidth);
  return clamp(Math.floor(Math.min(shape.box.height / 4, widthFit)), 12, 32);
}

/** A character's average width as a share of the font size, for Excalidraw's hand-drawn font. */
const averageCharWidth = 0.6;

/** Text fills the height it was written in, one line of the box per line of text. */
function textFontSize(box: Box, text: string): number {
  const lines = text.split("\n").length;
  return clamp(Math.round(box.height / (lines * 1.25)), 12, 96);
}

function clamp(value: number, min: number, max: number): number {
  return Math.min(Math.max(value, min), max);
}

/** A stable seed per id, so Excalidraw draws an element the same way on every update. */
function seedOf(id: string): number {
  let hash = 0;
  for (const char of id) {
    hash = (Math.imul(hash, 31) + (char.codePointAt(0) ?? 0)) | 0;
  }
  return Math.abs(hash) + 1;
}
