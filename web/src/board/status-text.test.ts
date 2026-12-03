import { describe, expect, it } from "vitest";
import { statusText } from "./status-text";

describe("statusText", () => {
  it("shows the phone, the stage and only the timings that are present", () => {
    const text = statusText(
      { phone: "connected", stage: "interpreting", timings: { captureToServerMs: 84.5, imageProcessingMs: null, interpretingMs: 1234 } },
      true,
    );
    expect(text).toEqual({ phone: "Phone connected", stage: "Interpreting", timings: ["Capture to server 85 ms", "AI 1.2 s"] });
  });

  it("shows no stage while idle", () => {
    const timings = { captureToServerMs: null, imageProcessingMs: null, interpretingMs: null };
    expect(statusText({ phone: "waitingForPhone", stage: "idle", timings }, true)).toEqual({
      phone: "Waiting for the phone",
      stage: null,
      timings: [],
    });
  });

  it("says it is connecting while the socket is down, whatever the last status was", () => {
    const timings = { captureToServerMs: 10, imageProcessingMs: 20, interpretingMs: 30 };
    expect(statusText({ phone: "connected", stage: "idle", timings }, false)).toEqual({
      phone: "Connecting to the server",
      stage: null,
      timings: [],
    });
  });
});
