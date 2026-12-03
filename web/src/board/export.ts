import { exportToBlob, exportToSvg, MIME_TYPES, serializeAsJSON } from "@excalidraw/excalidraw";
import type { ExcalidrawImperativeAPI } from "@excalidraw/excalidraw/types";

export type ExportFormat = "svg" | "png" | "json";

/**
 * Downloads the board as it is drawn. JSON is Excalidraw's own scene format, saved as `.excalidraw` so the
 * file opens straight in Excalidraw for editing there.
 */
export async function exportBoard(api: ExcalidrawImperativeAPI, format: ExportFormat): Promise<void> {
  const elements = api.getSceneElements();
  const files = api.getFiles();
  const appState = { ...api.getAppState(), exportBackground: true };
  switch (format) {
    case "svg": {
      const svg = await exportToSvg({ elements, appState, files });
      download(new Blob([svg.outerHTML], { type: MIME_TYPES.svg }), "inkcast-board.svg");
      return;
    }
    case "png":
      download(await exportToBlob({ elements, appState, files, mimeType: MIME_TYPES.png }), "inkcast-board.png");
      return;
    case "json":
      download(
        new Blob([serializeAsJSON(elements, appState, files, "local")], { type: MIME_TYPES.excalidraw }),
        "inkcast-board.excalidraw",
      );
      return;
  }
}

function download(blob: Blob, filename: string) {
  const url = URL.createObjectURL(blob);
  const link = document.createElement("a");
  link.href = url;
  link.download = filename;
  link.click();
  // Some browsers start reading the URL only after click() returns, so it is freed a little later.
  setTimeout(() => {
    URL.revokeObjectURL(url);
  }, 1000);
}
