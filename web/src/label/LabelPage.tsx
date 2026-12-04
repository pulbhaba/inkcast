import { useCallback, useEffect, useState } from "react";
import { isDrawing, isDrawingList, labelNames } from "../protocol/drawing";
import type { Drawing, LabelName, ListedDrawing } from "../protocol/drawing";
import { buildLabel, drawingUrl, labelForKey, labelKeys, neighbour, nextUnlabelled, progress, strokePoints, withLabel } from "./labelling";

/**
 * Labelling the drawings `inkcast --collect` saved: each one's photo with its traced strokes over it,
 * and a label picked by a person, with a button or its key. It shows no reading of the drawing.
 */
export function LabelPage() {
  const { drawings, current, setCurrent, note, setNote, error, save } = useLabelling();
  useLabelKeys(drawings, current, save, (id) => {
    setCurrent(id);
    setNote("");
  });

  if (drawings === null) {
    return <main className="label-page">{error ?? "Loading the drawings…"}</main>;
  }
  const counts = progress(drawings);
  const listed = drawings.find((drawing) => drawing.id === current);
  return (
    <main className="label-page">
      <DrawingList drawings={drawings} current={current} onPick={setCurrent} />
      <section className="label-page__main">
        <p className="label-page__progress">
          {counts.labelled} labelled, {counts.left} left of {drawings.length}
        </p>
        {error !== null && <p className="label-page__error">{error}</p>}
        {listed === undefined ? (
          <p>No drawings collected yet.</p>
        ) : (
          <>
            <DrawingView id={listed.id} />
            <LabelButtons chosen={listed.label} onPick={save} />
            <NoteField note={note} onChange={setNote} />
            <p className="label-page__hint">
              Press a label&apos;s key or click it to save and go to the next unlabelled drawing; ← and → move.
            </p>
          </>
        )}
      </section>
    </main>
  );
}

/** The drawing list, the drawing being labelled, its note, and saving a label with the PUT. */
function useLabelling() {
  const [drawings, setDrawings] = useState<ListedDrawing[] | null>(null);
  const [current, setCurrent] = useState<string | null>(null);
  const [note, setNote] = useState("");
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    fetchJson("/api/drawings")
      .then((body) => {
        if (!isDrawingList(body)) {
          throw new Error("the drawing list isn't in the expected form");
        }
        setDrawings(body.drawings);
        setCurrent(nextUnlabelled(body.drawings, null) ?? body.drawings[0]?.id ?? null);
      })
      .catch((failure: unknown) => {
        setError(`Couldn't list the drawings: ${String(failure)}`);
      });
  }, []);

  const save = useCallback(
    (label: LabelName) => {
      if (drawings === null || current === null) {
        return;
      }
      const id = current;
      fetch(`/api/drawings/${id}/label`, {
        method: "PUT",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(buildLabel(id, label, note, new Date())),
      })
        .then((response) => {
          if (response.status !== 204) {
            throw new Error(`the server answered ${String(response.status)}`);
          }
          const updated = withLabel(drawings, id, label);
          setDrawings(updated);
          setNote("");
          setError(null);
          setCurrent(nextUnlabelled(updated, id) ?? id);
        })
        .catch((failure: unknown) => {
          setError(`Couldn't save the label: ${String(failure)}`);
        });
    },
    [drawings, current, note],
  );

  return { drawings, current, setCurrent, note, setNote, error, save };
}

/** A label's key saves it; the arrow keys move through the list. Keys typed into the note are left alone. */
function useLabelKeys(
  drawings: ListedDrawing[] | null,
  current: string | null,
  save: (label: LabelName) => void,
  move: (id: string | null) => void,
) {
  useEffect(() => {
    const onKey = (event: KeyboardEvent) => {
      if (event.target instanceof HTMLInputElement || event.ctrlKey || event.metaKey || event.altKey) {
        return;
      }
      const label = labelForKey(event.key);
      if (label !== undefined) {
        save(label);
      } else if (drawings !== null && (event.key === "ArrowLeft" || event.key === "ArrowRight")) {
        move(neighbour(drawings, current, event.key === "ArrowLeft" ? -1 : 1));
      }
    };
    window.addEventListener("keydown", onKey);
    return () => {
      window.removeEventListener("keydown", onKey);
    };
  });
}

function NoteField({ note, onChange }: { note: string; onChange: (note: string) => void }) {
  return (
    <label className="label-page__note">
      Note (optional, such as what the writing says)
      <input
        type="text"
        value={note}
        onChange={(event) => {
          onChange(event.target.value);
        }}
        onKeyDown={(event) => {
          if (event.key === "Escape" || event.key === "Enter") {
            event.currentTarget.blur();
          }
        }}
      />
    </label>
  );
}

function DrawingList({ drawings, current, onPick }: { drawings: ListedDrawing[]; current: string | null; onPick: (id: string) => void }) {
  return (
    <nav className="label-page__list">
      {drawings.map((drawing) => (
        <button
          key={drawing.id}
          type="button"
          className={drawing.id === current ? "label-page__item label-page__item--current" : "label-page__item"}
          onClick={() => {
            onPick(drawing.id);
          }}
        >
          <span>{drawing.id}</span>
          <span className="label-page__item-label">{drawing.label ?? "–"}</span>
        </button>
      ))}
    </nav>
  );
}

function DrawingView({ id }: { id: string }) {
  const [drawing, setDrawing] = useState<{ id: string; value: Drawing } | null>(null);
  const [failed, setFailed] = useState<string | null>(null);

  useEffect(() => {
    let live = true;
    fetchJson(drawingUrl(id, ".json"))
      .then((body) => {
        if (!isDrawing(body)) {
          throw new Error("the drawing isn't in the expected form");
        }
        if (live) {
          setDrawing({ id, value: body });
          setFailed(null);
        }
      })
      .catch((failure: unknown) => {
        if (live) {
          setFailed(`${id}: ${String(failure)}`);
        }
      });
    return () => {
      live = false;
    };
  }, [id]);

  if (failed !== null) {
    return <p className="label-page__error">{failed}</p>;
  }
  if (drawing?.id !== id) {
    return <div className="label-page__drawing" />;
  }
  const { value } = drawing;
  const { width, height } = value.photoBox;
  return (
    <figure className="label-page__drawing">
      <div className="label-page__photo" style={{ aspectRatio: `${String(width)} / ${String(height)}` }}>
        <img src={drawingUrl(id, ".jpg")} alt={`Drawing ${id}`} />
        <svg viewBox={`0 0 ${String(width)} ${String(height)}`} aria-hidden="true">
          {value.strokes.map((stroke, index) => {
            const points = strokePoints(value, stroke.points);
            return stroke.closed ? <polygon key={index} points={points} /> : <polyline key={index} points={points} />;
          })}
        </svg>
      </div>
      <figcaption>
        {id} · {value.box.width}×{value.box.height} px · {value.strokes.length} stroke(s)
        {value.insideOf !== null && ` · inside region ${String(value.insideOf)}`}
      </figcaption>
    </figure>
  );
}

function LabelButtons({ chosen, onPick }: { chosen: LabelName | null; onPick: (label: LabelName) => void }) {
  return (
    <div className="label-page__labels">
      {labelNames.map((label, index) => (
        <button
          key={label}
          type="button"
          className={label === chosen ? "label-page__label label-page__label--chosen" : "label-page__label"}
          onClick={() => {
            onPick(label);
          }}
        >
          <kbd>{labelKeys[index]}</kbd> {label}
        </button>
      ))}
    </div>
  );
}

async function fetchJson(url: string): Promise<unknown> {
  const response = await fetch(url, { cache: "no-store" });
  if (!response.ok) {
    throw new Error(`the server answered ${String(response.status)}`);
  }
  return response.json();
}
