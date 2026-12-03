import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { describe, expect, it } from "vitest";
import { isBrowserMessage } from "./browser-message";

const examplesDir = join(import.meta.dirname, "../../../protocol/examples");

const readExamples = (folder: string): [string, unknown][] =>
  readdirSync(join(examplesDir, folder))
    .filter((name) => name.endsWith(".json"))
    .map((name): [string, unknown] => [name, JSON.parse(readFileSync(join(examplesDir, folder, name), "utf8"))]);

describe("BrowserMessage", () => {
  it.each(readExamples("browser-message"))("accepts the shared example %s", (_name, example) => {
    expect(isBrowserMessage(example)).toBe(true);
  });

  it.each(readExamples("invalid/browser-message"))("rejects the invalid example %s", (_name, example) => {
    expect(isBrowserMessage(example)).toBe(false);
  });
});
