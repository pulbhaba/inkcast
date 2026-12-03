import { describe, expect, it } from "vitest";
import type { Board, BoardObject, BoardOp } from "../protocol/browser-message";
import { applyPatch, initialSync, syncBoard } from "./board-state";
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

describe("syncBoard", () => {
  it("takes the whole board from initialState, even at a lower revision after a clear", () => {
    const { state } = syncBoard(initialSync, { type: "initialState", board });
    const cleared = syncBoard(state, { type: "initialState", board: { revision: 2, objects: [], connections: [] } });
    expect(cleared).toEqual({ state: { board: { revision: 2, objects: [], connections: [] }, awaitingState: false }, requestState: false });
  });

  it("requests the board once per gap and resumes when it arrives", () => {
    const start = { board, awaitingState: false };
    const gap = syncBoard(start, { type: "patch", revision: 5, ops: [] });
    expect(gap.requestState).toBe(true);
    const again = syncBoard(gap.state, { type: "patch", revision: 6, ops: [] });
    expect(again.requestState).toBe(false);
    const resumed = syncBoard(again.state, { type: "initialState", board: { ...board, revision: 6 } });
    expect(resumed.state).toEqual({ board: { ...board, revision: 6 }, awaitingState: false });
  });

  it("requests the board when a patch comes before any board", () => {
    expect(syncBoard(initialSync, { type: "patch", revision: 1, ops: [] }).requestState).toBe(true);
  });

  it("leaves the state alone for a replayed patch", () => {
    const start = { board, awaitingState: false };
    expect(syncBoard(start, { type: "patch", revision: 3, ops: [createDiamond] })).toEqual({ state: start, requestState: false });
  });
});
