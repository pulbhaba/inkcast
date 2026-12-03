import { describe, expect, it } from "vitest";
import type { Board, BoardObject, BoardOp } from "../protocol/browser-message";
import { applyPatch } from "./board-state";
import type { PatchResult } from "./board-state";

const board: Board = {
  revision: 3,
  objects: [
    { id: "obj-1", kind: "rectangle", box: { x: 120, y: 80, width: 240, height: 110 }, text: "API", regionIds: ["r1"] },
    { id: "obj-2", kind: "ink", box: { x: 900, y: 500, width: 60, height: 45 }, regionIds: ["r6"] },
  ],
  connections: [],
};

const diamond: BoardObject = {
  id: "obj-5",
  kind: "diamond",
  box: { x: 400, y: 600, width: 160, height: 160 },
  text: null,
  regionIds: ["r7"],
};
const createDiamond: BoardOp = { type: "createObject", object: diamond };

const appliedBoard = (result: PatchResult): Board => {
  if (result.kind !== "applied") {
    throw new Error(`expected the patch to apply, got ${result.kind}`);
  }
  return result.board;
};

describe("applyPatch", () => {
  it("applies the next revision and takes its revision", () => {
    const next = appliedBoard(applyPatch(board, { revision: 4, ops: [createDiamond] }));
    expect(next.revision).toBe(4);
    expect(next.objects.map((object) => object.id)).toEqual(["obj-1", "obj-2", "obj-5"]);
    expect(board.objects).toHaveLength(2);
  });

  it("ignores a patch at or below its revision", () => {
    expect(applyPatch(board, { revision: 3, ops: [createDiamond] })).toEqual({ kind: "stale" });
    expect(applyPatch(board, { revision: 1, ops: [createDiamond] })).toEqual({ kind: "stale" });
  });

  it("asks for the whole board when a revision is missing", () => {
    expect(applyPatch(board, { revision: 5, ops: [createDiamond] })).toEqual({ kind: "resync" });
  });

  it("changes only the fields an update carries", () => {
    const next = appliedBoard(
      applyPatch(board, { revision: 4, ops: [{ type: "updateObject", id: "obj-1", changes: { text: "API v2" } }] }),
    );
    expect(next.objects[0]).toEqual({ ...board.objects[0], text: "API v2" });

    const moved = appliedBoard(
      applyPatch(next, {
        revision: 5,
        ops: [{ type: "updateObject", id: "obj-1", changes: { box: { x: 0, y: 0, width: 10, height: 10 } } }],
      }),
    );
    expect(moved.objects[0]).toEqual({ ...next.objects[0], box: { x: 0, y: 0, width: 10, height: 10 } });
  });

  it("asks for the whole board when an update names an unknown object", () => {
    const ops: BoardOp[] = [{ type: "updateObject", id: "obj-9", changes: { text: "?" } }];
    expect(applyPatch(board, { revision: 4, ops })).toEqual({ kind: "resync" });
  });

  it("adds connections and replaces an object created again with the same id", () => {
    const next = appliedBoard(
      applyPatch(board, {
        revision: 4,
        ops: [
          {
            type: "createConnection",
            connection: { id: "con-1", kind: "line", from: "obj-1", to: null, points: [{ x: 0, y: 0 }, { x: 5, y: 5 }] },
          },
          { type: "createObject", object: { ...diamond, id: "obj-1" } },
        ],
      }),
    );
    expect(next.connections.map((connection) => connection.id)).toEqual(["con-1"]);
    expect(next.objects.map((object) => object.kind)).toEqual(["diamond", "ink"]);
  });
});
