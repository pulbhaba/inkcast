import { readFileSync } from "node:fs";
import { join } from "node:path";
import { describe, expect, it } from "vitest";
import { isBrowserMessage } from "../protocol/browser-message";
import type { Board } from "../protocol/browser-message";
import { toFileId, toSkeletons } from "./scene-mapper";
import type { FrameImage } from "./scene-mapper";

const readBoard = (): Board => {
  const path = join(import.meta.dirname, "../../../protocol/examples/browser-message/initial-state.json");
  const message: unknown = JSON.parse(readFileSync(path, "utf8"));
  if (!isBrowserMessage(message) || message.type !== "initialState") {
    throw new Error("the initialState example is not an initialState message");
  }
  return message.board;
};

const board = readBoard();
const frame: FrameImage = { fileId: toFileId("frame-1"), width: 1600, height: 1131 };

const byId = (skeletons: ReturnType<typeof toSkeletons>, id: string) => skeletons.find((skeleton) => skeleton.id === id);

describe("toSkeletons", () => {
  it("draws shapes in page pixels with their text as a label of their own", () => {
    const rectangle = byId(toSkeletons(board, frame), "obj-1");
    expect(rectangle).toMatchObject({ type: "rectangle", x: 120, y: 80, width: 240, height: 110.5 });
    expect(rectangle).toMatchObject({ label: { text: "API Gateway", id: "obj-1:label" } });
    expect(byId(toSkeletons(board, frame), "obj-2")).not.toHaveProperty("label");
  });

  it("sizes a label so its longest word fits across the shape", () => {
    const valid = { id: "obj-5", kind: "diamond" as const, box: { x: 0, y: 0, width: 160, height: 160 }, text: "Valid?", regionIds: [] };
    const skeleton = byId(toSkeletons({ ...board, objects: [valid] }, frame), "obj-5");
    expect(skeleton).toMatchObject({ label: { fontSize: 22 } });
  });

  it("draws text objects at their box", () => {
    expect(byId(toSkeletons(board, frame), "obj-3")).toMatchObject({ type: "text", x: 130, y: 400, text: "v1 draft" });
  });

  it("shows ink as its crop of the frame inside a dashed outline", () => {
    const skeletons = toSkeletons(board, frame);
    expect(byId(skeletons, "obj-4:image")).toMatchObject({
      type: "image",
      fileId: "frame-1",
      crop: { x: 900, y: 500, width: 60, height: 45, naturalWidth: 1600, naturalHeight: 1131 },
    });
    expect(byId(skeletons, "obj-4")).toMatchObject({ type: "rectangle", strokeStyle: "dashed" });
    expect(byId(skeletons, "obj-4:note")).toMatchObject({ type: "text", text: "check this" });
  });

  it("shows only the outline of ink until a frame has loaded", () => {
    const skeletons = toSkeletons(board, null);
    expect(byId(skeletons, "obj-4:image")).toBeUndefined();
    expect(byId(skeletons, "obj-4")).toMatchObject({ strokeStyle: "dashed" });
  });

  it("binds connections to the objects they join, with points relative to the first", () => {
    expect(byId(toSkeletons(board, frame), "con-1")).toMatchObject({
      type: "arrow",
      x: 360,
      y: 135,
      points: [
        [0, 0],
        [260, 15],
      ],
      start: { id: "obj-1" },
      end: { id: "obj-2" },
      endArrowhead: "arrow",
    });
  });

  it("draws a line without arrowheads and leaves an end free when it names no object on the board", () => {
    const line = {
      id: "con-2",
      kind: "line" as const,
      from: "obj-1",
      to: "obj-9",
      points: [
        { x: 240, y: 190 },
        { x: 240, y: 320 },
      ],
    };
    const skeleton = byId(toSkeletons({ ...board, connections: [line] }, frame), "con-2");
    expect(skeleton).toMatchObject({ type: "arrow", startArrowhead: null, endArrowhead: null, start: { id: "obj-1" } });
    expect(skeleton).not.toHaveProperty("end");
  });

  it("keeps ids and seeds when an object changes", () => {
    const before = toSkeletons(board, frame);
    const moved = { ...board, objects: board.objects.map((object) => ({ ...object, box: { ...object.box, x: object.box.x + 5 } })) };
    const after = toSkeletons(moved, frame);
    expect(after.map((skeleton) => [skeleton.id, "seed" in skeleton ? skeleton.seed : undefined])).toEqual(
      before.map((skeleton) => [skeleton.id, "seed" in skeleton ? skeleton.seed : undefined]),
    );
  });
});

type Skeleton = ReturnType<typeof toSkeletons>[number];

/** A numeric field of a skeleton, or NaN when it has none. */
const numberOf = (skeleton: Skeleton | undefined, field: "width" | "height" | "fontSize"): number => {
  const value: unknown = skeleton === undefined ? undefined : Reflect.get(skeleton, field);
  return typeof value === "number" ? value : Number.NaN;
};

describe("toSkeletons for polygons and bent connections", () => {
  it("draws a polygon as a closed line through its corners, filling its box", () => {
    const hexagon = { id: "obj-6", kind: "hexagon" as const, box: { x: 100, y: 200, width: 200, height: 100 }, text: null, regionIds: [] };
    const skeleton = byId(toSkeletons({ ...board, objects: [hexagon] }, frame), "obj-6");
    expect(skeleton).toMatchObject({ type: "line" });
    expect(skeleton?.x).toBeCloseTo(300);
    expect(skeleton?.y).toBeCloseTo(250);
    expect(numberOf(skeleton, "width")).toBeCloseTo(200);
    expect(numberOf(skeleton, "height")).toBeCloseTo(100);
    const near = (x: number, y: number): unknown[] => [expect.closeTo(x), expect.closeTo(y)];
    expect(skeleton).toMatchObject({
      points: [near(0, 0), near(-50, 50), near(-150, 50), near(-200, 0), near(-150, -50), near(-50, -50), near(0, 0)],
    });
  });

  it("turns a polygon about its box's centre and centres its label on it", () => {
    const triangle = {
      id: "obj-7",
      kind: "triangle" as const,
      box: { x: 0, y: 0, width: 100, height: 100 },
      text: "Go",
      regionIds: [],
      rotation: 90,
    };
    const skeletons = toSkeletons({ ...board, objects: [triangle] }, frame);
    // Turned a quarter clockwise, the apex points right.
    const outline = byId(skeletons, "obj-7");
    expect(outline?.x).toBeCloseTo(100);
    expect(outline?.y).toBeCloseTo(50);
    const label = byId(skeletons, "obj-7:label");
    expect(label).toMatchObject({ type: "text", text: "Go", textAlign: "center" });
    const width = 2 * numberOf(label, "fontSize") * 0.6;
    expect((label?.x ?? 0) + width / 2).toBeCloseTo(50);
  });

  it("draws every polygon kind and binds no connection to one", () => {
    const kinds = ["triangle", "pentagon", "hexagon", "star"] as const;
    const objects = kinds.map((kind, i) => ({ id: `p${String(i)}`, kind, box: { x: 0, y: 0, width: 80, height: 80 }, text: null, regionIds: [] }));
    const arrow = { id: "con-9", kind: "arrow" as const, from: "p0", to: "p1", points: [{ x: 0, y: 0 }, { x: 10, y: 0 }] };
    const skeletons = toSkeletons({ revision: 1, objects, connections: [arrow] }, frame);
    for (const [i, corners] of [4, 6, 7, 11].entries()) {
      expect(byId(skeletons, `p${String(i)}`)).toHaveProperty("points.length", corners);
    }
    expect(byId(skeletons, "con-9")).not.toHaveProperty("start");
    expect(byId(skeletons, "con-9")).not.toHaveProperty("end");
  });

  it("draws an elbow through its corners and a curve smoothly through its points", () => {
    const points = [
      { x: 0, y: 0 },
      { x: 50, y: 0 },
      { x: 50, y: 80 },
      { x: 120, y: 80 },
    ];
    const elbow = { id: "con-5", kind: "line" as const, from: null, to: null, points, route: "elbow" as const };
    const curve = { id: "con-6", kind: "arrow" as const, from: "obj-1", to: null, points, route: "curved" as const };
    const skeletons = toSkeletons({ ...board, connections: [elbow, curve] }, frame);
    const relative = [
      [0, 0],
      [50, 0],
      [50, 80],
      [120, 80],
    ];
    expect(byId(skeletons, "con-5")).toMatchObject({ type: "arrow", points: relative });
    expect(byId(skeletons, "con-5")).not.toHaveProperty("roundness");
    expect(byId(skeletons, "con-6")).toMatchObject({ type: "arrow", roundness: { type: 2 }, start: { id: "obj-1" }, points: relative });
  });
});
