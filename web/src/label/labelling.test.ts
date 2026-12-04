import { describe, expect, it } from "vitest";
import { isLabel } from "../protocol/drawing";
import type { Drawing, ListedDrawing } from "../protocol/drawing";
import { buildLabel, labelForKey, neighbour, nextUnlabelled, progress, strokePoints, withLabel } from "./labelling";

const list: ListedDrawing[] = [
  { id: "20261204-100432/0009-r3", label: null },
  { id: "20261204-100432/0008-r2", label: "ellipse" },
  { id: "20261204-100432/0007-r1", label: null },
];

describe("nextUnlabelled", () => {
  it("finds the next unlabelled drawing, skipping labelled ones and wrapping round", () => {
    expect(nextUnlabelled(list, null)).toBe("20261204-100432/0009-r3");
    expect(nextUnlabelled(list, "20261204-100432/0009-r3")).toBe("20261204-100432/0007-r1");
    expect(nextUnlabelled(list, "20261204-100432/0007-r1")).toBe("20261204-100432/0009-r3");
  });

  it("is null when everything else is labelled", () => {
    const done = withLabel(withLabel(list, "20261204-100432/0009-r3", "star"), "20261204-100432/0007-r1", "line");
    expect(nextUnlabelled(done, "20261204-100432/0007-r1")).toBeNull();
    expect(nextUnlabelled([], null)).toBeNull();
    expect(progress(done)).toEqual({ labelled: 3, left: 0 });
  });
});

describe("the other helpers", () => {
  it("counts labelled and left", () => {
    expect(progress(list)).toEqual({ labelled: 1, left: 2 });
  });

  it("moves within the list", () => {
    expect(neighbour(list, "20261204-100432/0009-r3", 1)).toBe("20261204-100432/0008-r2");
    expect(neighbour(list, "20261204-100432/0009-r3", -1)).toBe("20261204-100432/0009-r3");
    expect(neighbour(list, "20261204-100432/0007-r1", 1)).toBe("20261204-100432/0007-r1");
  });

  it("maps keys to labels", () => {
    expect(labelForKey("1")).toBe("rectangle");
    expect(labelForKey("0")).toBe("curved-connector");
    expect(labelForKey("R")).toBe("not-one-drawing");
    expect(labelForKey("x")).toBeUndefined();
  });

  it("builds a valid label, leaving a blank note out", () => {
    const now = new Date("2026-12-04T00:20:13.456Z");
    const label = buildLabel("20261204-100432/0007-r1", "arrow", "  ", now);
    expect(label).toEqual({
      format: "inkcast-label",
      version: 1,
      drawing: "20261204-100432/0007-r1",
      label: "arrow",
      labelledAt: "2026-12-04T00:20:13Z",
    });
    expect(isLabel(label)).toBe(true);
    const noted = buildLabel("20261204-100432/0007-r1", "writing", " API ", now);
    expect(noted.note).toBe("API");
    expect(isLabel(noted)).toBe(true);
  });

  it("places stroke points in the photo crop", () => {
    const drawing: Drawing = {
      format: "inkcast-drawing",
      version: 1,
      id: "20261204-100432/0007-r1",
      savedAt: "2026-12-04T00:04:40Z",
      page: { width: 100, height: 100 },
      region: 1,
      box: { x: 20, y: 30, width: 10, height: 10 },
      insideOf: null,
      photo: "0007-r1.jpg",
      photoBox: { x: 10, y: 25, width: 30, height: 20 },
      ink: "0007-r1.png",
      strokeWidth: 2,
      strokes: [],
    };
    expect(
      strokePoints(drawing, [
        [0, 0],
        [1.5, 2],
      ]),
    ).toBe("10.5,5.5 12,7.5");
  });
});
