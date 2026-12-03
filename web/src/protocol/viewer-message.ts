/*
 * Messages the browser sends to the server on /board. Hand-written to match the server's C++ types;
 * the guard below is checked against protocol/examples/ in a test.
 */
import { anyOf, literal, objectOf } from "./guards";
import type { Guard } from "./guards";

export type ViewerMessage = { type: "requestState" } | { type: "clear" };

export const isViewerMessage: Guard<ViewerMessage> = anyOf<ViewerMessage>(
  objectOf({ type: literal("requestState") }),
  objectOf({ type: literal("clear") }),
);
