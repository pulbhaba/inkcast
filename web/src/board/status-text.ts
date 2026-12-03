/** The words the status panel shows; kept apart from the component so they can be tested. */
import type { PhoneState, Stage, Timings } from "../protocol/browser-message";
import type { Status } from "./connection";

export type StatusText = { phone: string; stage: string | null; timings: string[] };

const phoneText: Record<PhoneState, string> = {
  waitingForPhone: "Waiting for the phone",
  connected: "Phone connected",
  disconnected: "Phone disconnected",
};

const stageText: Record<Stage, string | null> = {
  idle: null,
  processingImage: "Reading the page",
  interpreting: "Interpreting",
};

/** Before the first status, or while the socket is down, what the phone is doing isn't known. */
export function statusText(status: Status | null, open: boolean): StatusText {
  if (!open) {
    return { phone: "Connecting to the server", stage: null, timings: [] };
  }
  if (status === null) {
    return { phone: "Connected", stage: null, timings: [] };
  }
  return { phone: phoneText[status.phone], stage: stageText[status.stage], timings: timingsText(status.timings) };
}

/** Only the timings the server has measured are shown. */
function timingsText(timings: Timings): string[] {
  const labelled: [string, number | null][] = [
    ["Capture to server", timings.captureToServerMs],
    ["Image", timings.imageProcessingMs],
    ["AI", timings.interpretingMs],
  ];
  return labelled.flatMap(([label, ms]) => (ms === null ? [] : [`${label} ${formatMs(ms)}`]));
}

function formatMs(ms: number): string {
  return ms < 1000 ? `${String(Math.round(ms))} ms` : `${(ms / 1000).toFixed(1)} s`;
}
