/*
 * The labelling page's logic, apart from React so it can be tested. The page only ever shows a
 * person's own labels: it never suggests one.
 */
import { labelNames } from "../protocol/drawing";
import type { Drawing, Label, LabelName, ListedDrawing } from "../protocol/drawing";

/** The key for each label, in `labelNames` order: 1 to 9 and 0, then the letters under them. */
export const labelKeys: readonly string[] = ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "q", "w", "e", "r"];

/** The label a key press picks, if any. */
export function labelForKey(key: string): LabelName | undefined {
  const index = labelKeys.indexOf(key.toLowerCase());
  return index === -1 ? undefined : labelNames[index];
}

/** The first unlabelled drawing after `fromId` in list order, wrapping round; null when none is left. */
export function nextUnlabelled(drawings: readonly ListedDrawing[], fromId: string | null): string | null {
  const start = drawings.findIndex((drawing) => drawing.id === fromId);
  for (let step = 1; step <= drawings.length; step += 1) {
    const candidate = drawings[(start + step) % drawings.length];
    if (candidate !== undefined && candidate.label === null && candidate.id !== fromId) {
      return candidate.id;
    }
  }
  return null;
}

/** The drawing `offset` places from `id` in the list, kept within it. */
export function neighbour(drawings: readonly ListedDrawing[], id: string | null, offset: number): string | null {
  const index = drawings.findIndex((drawing) => drawing.id === id);
  const target = drawings[Math.min(drawings.length - 1, Math.max(0, index + offset))];
  return target?.id ?? null;
}

/** The label file for a drawing; a blank note is left out. */
export function buildLabel(drawing: string, label: LabelName, note: string, now: Date): Label {
  const labelledAt = now.toISOString().replace(/\.\d{3}Z$/, "Z");
  const trimmed = note.trim();
  return trimmed === ""
    ? { format: "inkcast-label", version: 1, drawing, label, labelledAt }
    : { format: "inkcast-label", version: 1, drawing, label, labelledAt, note: trimmed };
}

/** The list with one drawing's label set. */
export function withLabel(drawings: readonly ListedDrawing[], id: string, label: LabelName): ListedDrawing[] {
  return drawings.map((drawing) => (drawing.id === id ? { ...drawing, label } : drawing));
}

export function progress(drawings: readonly ListedDrawing[]): { labelled: number; left: number } {
  const labelled = drawings.filter((drawing) => drawing.label !== null).length;
  return { labelled, left: drawings.length - labelled };
}

/** Where one of a drawing's files is served, by its suffix such as `.jpg`. */
export function drawingUrl(id: string, suffix: ".json" | ".jpg" | ".png" | ".label.json"): string {
  return `/api/drawings/${id}${suffix}`;
}

/** A stroke's points as an SVG `points` list, in the photo crop's pixels (a point is a pixel's centre). */
export function strokePoints(drawing: Drawing, points: readonly [number, number][]): string {
  const dx = drawing.box.x - drawing.photoBox.x + 0.5;
  const dy = drawing.box.y - drawing.photoBox.y + 0.5;
  return points.map(([x, y]) => `${String(x + dx)},${String(y + dy)}`).join(" ");
}
