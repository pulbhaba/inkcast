/*
 * The browser's copy of the board, kept in step with the server by revision: every patch carries the
 * board's revision after it, so a patch at or below ours is a replay and one further ahead means we
 * missed something and must ask for the whole board again.
 */
import type { Board, BoardObject, BoardObjectChanges, BoardOp, Connection } from "../protocol/browser-message";

export type Patch = { revision: number; ops: BoardOp[] };

/** `resync` means the board can't be brought up to date from this patch; send `requestState`. */
export type PatchResult = { kind: "applied"; board: Board } | { kind: "stale" } | { kind: "resync" };

/** What the browser knows: the board once `initialState` has arrived, and whether it has asked for it again. */
export type SyncState = { board: Board | null; awaitingState: boolean };

export type BoardMessage = { type: "initialState"; board: Board } | ({ type: "patch" } & Patch);

export const initialSync: SyncState = { board: null, awaitingState: false };

/**
 * Takes a board message and says whether to send `requestState`. It asks once per gap: patches that keep
 * arriving while the answer is on its way would otherwise each send another request.
 */
export function syncBoard(state: SyncState, message: BoardMessage): { state: SyncState; requestState: boolean } {
  if (message.type === "initialState") {
    return { state: { board: message.board, awaitingState: false }, requestState: false };
  }
  const result: PatchResult = state.board === null ? { kind: "resync" } : applyPatch(state.board, message);
  switch (result.kind) {
    case "applied":
      return { state: { ...state, board: result.board }, requestState: false };
    case "stale":
      return { state, requestState: false };
    case "resync":
      return { state: { ...state, awaitingState: true }, requestState: !state.awaitingState };
  }
}

export function applyPatch(board: Board, patch: Patch): PatchResult {
  if (patch.revision <= board.revision) {
    return { kind: "stale" };
  }
  if (patch.revision > board.revision + 1) {
    return { kind: "resync" };
  }
  let next: Board = { ...board, revision: patch.revision };
  for (const op of patch.ops) {
    const applied = applyOp(next, op);
    if (applied === null) {
      return { kind: "resync" };
    }
    next = applied;
  }
  return { kind: "applied", board: next };
}

/** Returns null when the op names an object we don't have, which only happens if we are out of step. */
function applyOp(board: Board, op: BoardOp): Board | null {
  switch (op.type) {
    case "createObject":
      return { ...board, objects: upsert(board.objects, op.object) };
    case "updateObject": {
      const object = board.objects.find((candidate) => candidate.id === op.id);
      if (object === undefined) {
        return null;
      }
      return { ...board, objects: upsert(board.objects, withChanges(object, op.changes)) };
    }
    case "createConnection":
      return { ...board, connections: upsert(board.connections, op.connection) };
  }
}

/** Only the fields present in `changes` change; an ink object has no text to change. */
function withChanges(object: BoardObject, changes: BoardObjectChanges): BoardObject {
  const box = changes.box ?? object.box;
  const regionIds = changes.regionIds ?? object.regionIds;
  switch (object.kind) {
    case "ink":
      return { ...object, box, regionIds };
    case "text":
      return { ...object, box, regionIds, text: changes.text ?? object.text };
    case "rectangle":
    case "ellipse":
    case "diamond":
    case "triangle":
    case "pentagon":
    case "hexagon":
    case "star":
      return { ...object, box, regionIds, text: changes.text ?? object.text };
  }
}

/** Replaces the item with the same id in place, so drawing order stays stable, or appends it. */
function upsert<T extends BoardObject | Connection>(items: T[], item: T): T[] {
  const index = items.findIndex((candidate) => candidate.id === item.id);
  return index === -1 ? [...items, item] : items.map((candidate, i) => (i === index ? item : candidate));
}
