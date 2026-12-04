import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { describe, expect, it } from "vitest";
import { isDrawing, isLabel } from "./drawing";

const examplesDir = join(import.meta.dirname, "../../../protocol/examples");

const readExamples = (folder: string): [string, unknown][] =>
  readdirSync(join(examplesDir, folder))
    .filter((name) => name.endsWith(".json"))
    .map((name): [string, unknown] => [name, JSON.parse(readFileSync(join(examplesDir, folder, name), "utf8"))]);

describe("Drawing and Label", () => {
  it.each(readExamples("drawing"))("accepts the shared example %s", (_name, example) => {
    expect(isDrawing(example) || isLabel(example)).toBe(true);
  });

  it.each(readExamples("invalid/drawing"))("rejects the invalid example %s", (_name, example) => {
    expect(isDrawing(example)).toBe(false);
    expect(isLabel(example)).toBe(false);
  });
});
