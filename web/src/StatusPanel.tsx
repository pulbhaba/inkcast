import type { ExcalidrawImperativeAPI } from "@excalidraw/excalidraw/types";
import { useEffect, useState } from "react";
import type { Status } from "./board/connection";
import { exportBoard } from "./board/export";
import type { ExportFormat } from "./board/export";
import { statusText } from "./board/status-text";
import type { Warning } from "./board/use-board-connection";

type StatusPanelProps = {
  status: Status | null;
  open: boolean;
  api: ExcalidrawImperativeAPI | null;
  onClear: () => void;
};

/** A small bar in the corner: the board is what a call sees when the tab is shared, so this stays out of its way. */
export function StatusPanel({ status, open, api, onClear }: StatusPanelProps) {
  const text = statusText(status, open);
  const phone = open ? (status?.phone ?? "unknown") : "offline";
  const clear = () => {
    if (window.confirm("Clear the board for a new sheet of paper? This can't be undone.")) {
      onClear();
    }
  };

  return (
    <aside className="status-panel" data-testid="board-status">
      <span className={`status-panel__dot status-panel__dot--${phone}`} aria-hidden="true" />
      <span>{text.phone}</span>
      {text.stage !== null && <span className="status-panel__stage">{text.stage}</span>}
      {text.timings.map((timing) => (
        <span key={timing} className="status-panel__timing">
          {timing}
        </span>
      ))}
      <span className="status-panel__actions">
        <button type="button" onClick={clear} disabled={!open}>
          Clear
        </button>
        <ExportMenu api={api} />
        <FullscreenButton />
      </span>
    </aside>
  );
}

const exportFormats: { format: ExportFormat; label: string }[] = [
  { format: "svg", label: "SVG" },
  { format: "png", label: "PNG" },
  { format: "json", label: "JSON" },
];

function ExportMenu({ api }: { api: ExcalidrawImperativeAPI | null }) {
  const exportAs = (format: ExportFormat) => {
    if (api !== null) {
      exportBoard(api, format).catch((error: unknown) => {
        console.error(`Exporting the board as ${format} failed`, error);
      });
    }
  };

  return (
    <details className="status-panel__export">
      <summary>Export</summary>
      <span className="status-panel__menu">
        {exportFormats.map(({ format, label }) => (
          <button
            key={format}
            type="button"
            disabled={api === null}
            onClick={() => {
              exportAs(format);
            }}
          >
            {label}
          </button>
        ))}
      </span>
    </details>
  );
}

function FullscreenButton() {
  const [fullscreen, setFullscreen] = useState(document.fullscreenElement !== null);

  useEffect(() => {
    const update = () => {
      setFullscreen(document.fullscreenElement !== null);
    };
    document.addEventListener("fullscreenchange", update);
    return () => {
      document.removeEventListener("fullscreenchange", update);
    };
  }, []);

  const toggle = () => {
    const change = fullscreen ? document.exitFullscreen() : document.documentElement.requestFullscreen();
    change.catch((error: unknown) => {
      console.warn("The browser refused to change fullscreen", error);
    });
  };

  return (
    <button type="button" onClick={toggle} disabled={!document.fullscreenEnabled}>
      {fullscreen ? "Exit fullscreen" : "Fullscreen"}
    </button>
  );
}

/** Warnings show for a few seconds at the bottom, then go; the hook removes them. */
export function Warnings({ warnings }: { warnings: Warning[] }) {
  return (
    <div className="warnings" role="status" aria-live="polite">
      {warnings.map((warning) => (
        <p key={warning.id} className="warnings__item">
          {warning.message}
        </p>
      ))}
    </div>
  );
}
