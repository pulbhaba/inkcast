import { CaptureUpdateAction, convertToExcalidrawElements, Excalidraw } from "@excalidraw/excalidraw";
import type { ExcalidrawImperativeAPI } from "@excalidraw/excalidraw/types";
import "@excalidraw/excalidraw/index.css";
import { useEffect, useState } from "react";
import type { Board } from "./protocol/browser-message";
import { toSkeletons } from "./board/scene-mapper";
import { useFrameImage } from "./board/use-frame-image";

type BoardViewProps = {
  board: Board | null;
  api: ExcalidrawImperativeAPI | null;
  onApi: (api: ExcalidrawImperativeAPI) => void;
};

/** Nothing on the canvas can be edited, loaded or saved: the board belongs to the paper. */
const uiOptions = {
  canvasActions: {
    changeViewBackgroundColor: false,
    clearCanvas: false,
    export: false,
    loadScene: false,
    saveAsImage: false,
    saveToActiveFile: false,
    toggleTheme: null,
  },
  tools: { image: false },
} as const;

/** The read-only board, redrawn from the board state on every change and fitted to the view. */
export function BoardView({ board, api, onApi }: BoardViewProps) {
  const frame = useFrameImage(api, board);
  const fontsLoaded = useFontsLoaded();

  useEffect(() => {
    if (api === null || board === null) {
      return;
    }
    const elements = convertToExcalidrawElements(toSkeletons(board, frame), { regenerateIds: false });
    api.updateScene({ elements, captureUpdate: CaptureUpdateAction.NEVER });
    fitToView(api);
  }, [api, board, frame, fontsLoaded]);

  // Going fullscreen or resizing the window changes the view, so the board is fitted again.
  useEffect(() => {
    if (api === null) {
      return;
    }
    const refit = () => {
      requestAnimationFrame(() => {
        fitToView(api);
      });
    };
    window.addEventListener("resize", refit);
    return () => {
      window.removeEventListener("resize", refit);
    };
  }, [api]);

  return <Excalidraw excalidrawAPI={onApi} viewModeEnabled zenModeEnabled UIOptions={uiOptions} />;
}

/**
 * Counts finished font loads. Text is measured when the scene is built, and Excalidraw loads its hand-drawn
 * font only once text needs it, so the first board is measured with a fallback font and has to be rebuilt.
 */
function useFontsLoaded(): number {
  const [loads, setLoads] = useState(0);
  useEffect(() => {
    const count = () => {
      setLoads((previous) => previous + 1);
    };
    document.fonts.addEventListener("loadingdone", count);
    return () => {
      document.fonts.removeEventListener("loadingdone", count);
    };
  }, []);
  return loads;
}

function fitToView(api: ExcalidrawImperativeAPI) {
  if (api.getSceneElements().length > 0) {
    api.scrollToContent(undefined, { fitToContent: true, animate: false, viewportZoomFactor: 0.9 });
  }
}
