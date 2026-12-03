import { getDataURL, MIME_TYPES } from "@excalidraw/excalidraw";
import type { ExcalidrawImperativeAPI } from "@excalidraw/excalidraw/types";
import { useEffect, useState } from "react";
import type { Board } from "../protocol/browser-message";
import { toFileId } from "./scene-mapper";
import type { FrameImage } from "./scene-mapper";

/**
 * Loads /frame.jpg into Excalidraw whenever the board's ink objects change, so each one can show its crop of
 * the page. Ink stays on the paper, so the newest frame shows every ink object; other changes don't refetch.
 */
export function useFrameImage(api: ExcalidrawImperativeAPI | null, board: Board | null): FrameImage | null {
  const [frame, setFrame] = useState<FrameImage | null>(null);
  const inkKey = JSON.stringify(board?.objects.filter((object) => object.kind === "ink") ?? []);

  useEffect(() => {
    if (api === null || inkKey === "[]") {
      return;
    }
    let cancelled = false;
    void loadFrame(api).then((loaded) => {
      if (!cancelled && loaded !== null) {
        setFrame(loaded);
      }
    });
    return () => {
      cancelled = true;
    };
  }, [api, inkKey]);

  return frame;
}

let loadCount = 0;

/** Each load gets a new file id: Excalidraw keeps a file's image once it has one, even if the data changes. */
async function loadFrame(api: ExcalidrawImperativeAPI): Promise<FrameImage | null> {
  try {
    const response = await fetch("/frame.jpg", { cache: "no-store" });
    if (!response.ok) {
      return null;
    }
    const blob = await response.blob();
    const [dataURL, bitmap] = await Promise.all([getDataURL(blob), createImageBitmap(blob)]);
    const { width, height } = bitmap;
    bitmap.close();
    loadCount += 1;
    const fileId = toFileId(`frame-${String(loadCount)}`);
    api.addFiles([{ id: fileId, mimeType: MIME_TYPES.jpg, dataURL, created: Date.now() }]);
    return { fileId, width, height };
  } catch (error) {
    console.warn("Could not load /frame.jpg", error);
    return null;
  }
}
