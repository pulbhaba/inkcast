import { StrictMode, Suspense, lazy } from "react";
import { createRoot } from "react-dom/client";
import "./index.css";

// Each page loads its own code, so the labelling page never loads Excalidraw.
const Page =
  window.location.pathname === "/label"
    ? lazy(async () => ({ default: (await import("./label/LabelPage")).LabelPage }))
    : lazy(async () => ({ default: (await import("./BoardPage")).BoardPage }));

const root = document.getElementById("root");
if (root === null) {
  throw new Error("index.html has no #root element");
}
createRoot(root).render(
  <StrictMode>
    <Suspense fallback={null}>
      <Page />
    </Suspense>
  </StrictMode>,
);
