/*
 * The WebSocket to the server's /board endpoint. It keeps the board in step by revision, reconnects with
 * backoff when the server goes away, and hands the board, the status and warnings to its listener. On every
 * (re)connect the server sends `initialState` first, so nothing has to be replayed by hand.
 */
import { isBrowserMessage } from "../protocol/browser-message";
import type { Board, BrowserMessage } from "../protocol/browser-message";
import type { ViewerMessage } from "../protocol/viewer-message";
import { initialSync, syncBoard } from "./board-state";

export type Status = Omit<Extract<BrowserMessage, { type: "status" }>, "type">;

export type ConnectionListener = {
  onBoard: (board: Board) => void;
  onStatus: (status: Status) => void;
  onWarning: (message: string) => void;
  onOpenChange: (open: boolean) => void;
};

export type BoardConnection = {
  /** Returns false when the socket isn't open, so the message was not sent. */
  send: (message: ViewerMessage) => boolean;
  close: () => void;
};

/** The page is served by the server itself, so the board lives on the same host, over TLS when the page is. */
export function boardSocketUrl(location: Pick<Location, "protocol" | "host">): string {
  return `${location.protocol === "https:" ? "wss:" : "ws:"}//${location.host}/board`;
}

/** Half a second, doubling up to ten seconds: quick after a blip, gentle on a server that is down. */
export function reconnectDelayMs(attempt: number): number {
  return Math.min(500 * 2 ** attempt, 10_000);
}

export function connectBoard(url: string, listener: ConnectionListener): BoardConnection {
  let socket: WebSocket | null = null;
  let attempt = 0;
  let reconnectTimer: ReturnType<typeof setTimeout> | undefined;
  let closed = false;
  let sync = initialSync;

  const send = (message: ViewerMessage): boolean => {
    if (socket?.readyState !== WebSocket.OPEN) {
      return false;
    }
    socket.send(JSON.stringify(message));
    return true;
  };

  const receive = (message: BrowserMessage) => {
    switch (message.type) {
      case "initialState":
      case "patch": {
        const result = syncBoard(sync, message);
        if (result.state.board !== null && result.state.board !== sync.board) {
          listener.onBoard(result.state.board);
        }
        sync = result.state;
        if (result.requestState) {
          send({ type: "requestState" });
        }
        return;
      }
      case "status":
        listener.onStatus({ phone: message.phone, stage: message.stage, timings: message.timings });
        return;
      case "warning":
        listener.onWarning(message.message);
        return;
    }
  };

  const open = () => {
    const current = new WebSocket(url);
    socket = current;
    current.onopen = () => {
      attempt = 0;
      listener.onOpenChange(true);
    };
    current.onmessage = (event: MessageEvent<unknown>) => {
      const message = parseMessage(event.data);
      if (message !== null) {
        receive(message);
      }
    };
    // A failed connection fires close as well, so this is the one place that schedules a retry.
    current.onclose = () => {
      socket = null;
      listener.onOpenChange(false);
      if (!closed) {
        reconnectTimer = setTimeout(open, reconnectDelayMs(attempt));
        attempt += 1;
      }
    };
  };

  open();
  return {
    send,
    close: () => {
      closed = true;
      clearTimeout(reconnectTimer);
      socket?.close();
    },
  };
}

/** A message we can't read is logged and dropped: the next initialState or patch puts things right. */
function parseMessage(data: unknown): BrowserMessage | null {
  if (typeof data !== "string") {
    console.warn("Ignoring a binary message on /board");
    return null;
  }
  try {
    const message: unknown = JSON.parse(data);
    if (isBrowserMessage(message)) {
      return message;
    }
  } catch {
    // Reported below with the other unreadable messages.
  }
  console.warn("Ignoring an unreadable message on /board", data);
  return null;
}
