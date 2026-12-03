import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { Board } from "../protocol/browser-message";
import { boardSocketUrl, connectBoard, reconnectDelayMs } from "./connection";
import type { ConnectionListener } from "./connection";

/** Just enough of a WebSocket for connectBoard: the test plays the server through `serverSends`. */
class FakeSocket {
  static readonly OPEN = 1;
  static readonly sockets: FakeSocket[] = [];
  readyState = 0;
  readonly sent: unknown[] = [];
  onopen: (() => void) | null = null;
  onmessage: ((event: { data: unknown }) => void) | null = null;
  onclose: (() => void) | null = null;

  constructor(readonly url: string) {
    FakeSocket.sockets.push(this);
  }

  send(data: string) {
    this.sent.push(JSON.parse(data));
  }

  close() {
    this.readyState = 3;
    this.onclose?.();
  }

  serverOpens() {
    this.readyState = FakeSocket.OPEN;
    this.onopen?.();
  }

  serverSends(message: unknown) {
    this.onmessage?.({ data: JSON.stringify(message) });
  }
}

const board: Board = { revision: 3, objects: [], connections: [] };

const listener = (): ConnectionListener & { boards: Board[] } => {
  const boards: Board[] = [];
  return { boards, onBoard: (next) => boards.push(next), onStatus: vi.fn(), onWarning: vi.fn(), onOpenChange: vi.fn() };
};

const lastSocket = (): FakeSocket => {
  const socket = FakeSocket.sockets.at(-1);
  if (socket === undefined) {
    throw new Error("no socket was opened");
  }
  return socket;
};

describe("boardSocketUrl", () => {
  it("uses the page's host and matches its TLS", () => {
    expect(boardSocketUrl({ protocol: "http:", host: "localhost:8686" })).toBe("ws://localhost:8686/board");
    expect(boardSocketUrl({ protocol: "https:", host: "box.example.ts.net" })).toBe("wss://box.example.ts.net/board");
  });
});

describe("reconnectDelayMs", () => {
  it("backs off from half a second up to ten seconds", () => {
    expect([0, 1, 2, 5, 20].map(reconnectDelayMs)).toEqual([500, 1000, 2000, 10_000, 10_000]);
  });
});

describe("connectBoard", () => {
  beforeEach(() => {
    vi.useFakeTimers();
    vi.stubGlobal("WebSocket", FakeSocket);
    FakeSocket.sockets.length = 0;
  });

  afterEach(() => {
    vi.unstubAllGlobals();
    vi.useRealTimers();
  });

  it("applies patches in order and asks for the board on a gap", () => {
    const events = listener();
    const connection = connectBoard("ws://test/board", events);
    const socket = lastSocket();
    socket.serverOpens();
    socket.serverSends({ type: "initialState", board });
    socket.serverSends({ type: "patch", revision: 3, ops: [] });
    socket.serverSends({ type: "patch", revision: 4, ops: [] });
    socket.serverSends({ type: "patch", revision: 6, ops: [] });

    expect(events.boards.map((next) => next.revision)).toEqual([3, 4]);
    expect(socket.sent).toEqual([{ type: "requestState" }]);
    connection.close();
  });

  it("reconnects after the server goes away", () => {
    const events = listener();
    const connection = connectBoard("ws://test/board", events);
    lastSocket().serverOpens();
    lastSocket().close();
    expect(FakeSocket.sockets).toHaveLength(1);

    vi.advanceTimersByTime(reconnectDelayMs(0));
    expect(FakeSocket.sockets).toHaveLength(2);
    connection.close();
    vi.advanceTimersByTime(60_000);
    expect(FakeSocket.sockets).toHaveLength(2);
  });

  it("sends viewer messages only while open", () => {
    const connection = connectBoard("ws://test/board", listener());
    expect(connection.send({ type: "clear" })).toBe(false);
    lastSocket().serverOpens();
    expect(connection.send({ type: "clear" })).toBe(true);
    expect(lastSocket().sent).toEqual([{ type: "clear" }]);
    connection.close();
  });
});
