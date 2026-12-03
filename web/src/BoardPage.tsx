import type { ExcalidrawImperativeAPI } from "@excalidraw/excalidraw/types";
import { useState } from "react";
import { BoardView } from "./BoardView";
import { StatusPanel, Warnings } from "./StatusPanel";
import { useBoardConnection } from "./board/use-board-connection";

/** The live board, kept in step with the server over /board, with its status and actions laid over it. */
export function BoardPage() {
  const { board, status, open, warnings, send } = useBoardConnection();
  const [api, setApi] = useState<ExcalidrawImperativeAPI | null>(null);

  return (
    <main className="board-page">
      <div className="board-page__canvas" data-testid="board-canvas">
        <BoardView board={board} api={api} onApi={setApi} />
      </div>
      <StatusPanel
        status={status}
        open={open}
        api={api}
        onClear={() => {
          send({ type: "clear" });
        }}
      />
      <Warnings warnings={warnings} />
    </main>
  );
}
