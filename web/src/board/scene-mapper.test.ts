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
