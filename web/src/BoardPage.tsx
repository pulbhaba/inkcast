import { Excalidraw } from "@excalidraw/excalidraw";
import "@excalidraw/excalidraw/index.css";

/** The read-only board. Until the live board arrives (milestone 4) it shows an empty canvas. */
export function BoardPage() {
  return (
    <main className="board-page">
      <header className="board-page__header" data-testid="board-status">
        Inkcast: waiting for the phone
      </header>
      <div className="board-page__canvas" data-testid="board-canvas">
        <Excalidraw viewModeEnabled zenModeEnabled />
      </div>
    </main>
  );
}
