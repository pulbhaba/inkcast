import { useCallback, useEffect, useRef, useState } from "react";
import type { Board } from "../protocol/browser-message";
import type { ViewerMessage } from "../protocol/viewer-message";
import { boardSocketUrl, connectBoard } from "./connection";
import type { BoardConnection, Status } from "./connection";

export type Warning = { id: number; message: string };

/** How long a warning stays on screen: long enough to read, short enough not to clutter a shared screen. */
const warningMs = 6000;

export type BoardConnectionState = {
  board: Board | null;
  status: Status | null;
  open: boolean;
  warnings: Warning[];
  send: (message: ViewerMessage) => boolean;
};

/** Connects to /board for as long as the component is mounted. */
export function useBoardConnection(): BoardConnectionState {
  const [board, setBoard] = useState<Board | null>(null);
  const [status, setStatus] = useState<Status | null>(null);
  const [open, setOpen] = useState(false);
  const [warnings, setWarnings] = useState<Warning[]>([]);
  const connection = useRef<BoardConnection | null>(null);

  useEffect(() => {
    let nextWarningId = 0;
    const current = connectBoard(boardSocketUrl(window.location), {
      onBoard: setBoard,
      onStatus: setStatus,
      onOpenChange: setOpen,
      onWarning: (message) => {
        const id = nextWarningId++;
        setWarnings((shown) => [...shown, { id, message }]);
        setTimeout(() => {
          setWarnings((shown) => shown.filter((warning) => warning.id !== id));
        }, warningMs);
      },
    });
    connection.current = current;
    return () => {
      current.close();
      connection.current = null;
    };
  }, []);

  const send = useCallback((message: ViewerMessage) => connection.current?.send(message) ?? false, []);

  return { board, status, open, warnings, send };
}
