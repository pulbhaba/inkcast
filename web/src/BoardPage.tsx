import type { ExcalidrawImperativeAPI } from "@excalidraw/excalidraw/types";
import { useState } from "react";
import { BoardView } from "./BoardView";
import { useBoardConnection } from "./board/use-board-connection";

/** The live board, kept in step with the server over /board. */
export function BoardPage() {
  const { board } = useBoardConnection();
  const [api, setApi] = useState<ExcalidrawImperativeAPI | null>(null);

  return (
    <main className="board-page">
      <div className="board-page__canvas" data-testid="board-canvas">
        <BoardView board={board} api={api} onApi={setApi} />
      </div>
    </main>
  );
}
