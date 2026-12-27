// previewRehearsal.js — preview is a rehearsal, not an edit.
//
// Before this, everything that happened during a preview reached the authored document and stayed
// there. Two separate routes:
//
//   • a script's set() — in the editor there is no runtime host, so panelRuntime writes straight
//     through updateControlProperty(), the same function every Properties-panel editor calls;
//   • a gesture on one of the ~12 components whose preview handlers call updateControlProperty()
//     directly (Envelope, Matrix, Joystick, Crossfader, Ribbon, Macro, Orbit, Looper, Router,
//     Timbre, Turing, Constellation) — so merely dragging an envelope in preview edited the file.
//
// Both then autosaved, and stopping preview restored nothing. There was no way back: no undo step
// the author would recognise as theirs, and nothing on disk from before the run.
//
// So: snapshot the panels store when preview starts, put it back when preview stops. Not an undo
// step — a bracket around the whole run. The undo stack is the wrong tool for this (50 slots, and
// one animation at 60Hz evicts every real edit under it), which is why recording is suspended for
// the duration instead.
//
// The editor locks control authoring while previewing —
// the Properties panel swaps to the Preview Inspector and the canvas gates keys, drag, resize and
// the context menu. The Script Editor remains editable, however: its authored scripts must survive
// the restore even when their workspace has already been saved and closed.
//
// NOT rehearsed:
//   • authored panel scripts, including their source, bindings, additions and deletions;
//   • the exported player, which owns its document and never puts it back (setRuntimeHost turns
//     this off — see panelRuntime.setRuntimeHost);
//   • MIDI. A rehearsal is about the document; messages already sent to a synth cannot be unsent,
//     and pretending otherwise would be worse than not trying;
//   • ce.storage settings, which write panel.scripting.settings outside the store on purpose —
//     saveSetting("panel") means "remember this", and a rehearsal that forgot it would make the
//     verb useless.

import { get } from 'svelte/store';
import { panels, setAutosaveSuspended } from './panels.js';
import { setHistoryRecordingSuppressed } from './history.js';

/**
 * The document as it was when preview started, or null when no rehearsal is running.
 *
 * Held parsed rather than as text because ce.panel.keep() patches it: keeping a change means
 * writing today's value into the photograph, so that putting the photograph back preserves it.
 */
let saved = null;

/** The editor rehearses; the player does not. */
let enabled = true;

/**
 * Turn rehearsing off (the player) or on (the editor).
 *
 * The player installs a runtime host and owns its document: its "preview" is the plugin running,
 * and its panel is reloaded from the .conspire rather than restored from a snapshot.
 */
export function setPreviewRehearsalEnabled(on) {
  enabled = on !== false;
  if (!enabled && saved !== null) {
    // Mid-rehearsal when the host arrives: drop the snapshot rather than apply it, since the
    // document that follows is the player's, not the one we photographed.
    saved = null;
    setHistoryRecordingSuppressed(false);
    setAutosaveSuspended(false);
  }
}

/** Whether a rehearsal is currently open. */
export function isRehearsing() {
  return saved !== null;
}

/**
 * Photograph the document, and stop recording undo steps and autosaving until the rehearsal ends.
 *
 * A failed serialisation leaves no snapshot and no suspension: better to keep today's behaviour
 * for that panel than to suspend the safety net and then have nothing to restore from.
 */
export function beginPreviewRehearsal() {
  if (!enabled || saved !== null) return false;
  try {
    saved = JSON.parse(JSON.stringify(get(panels)));
  } catch {
    saved = null;
    return false;
  }
  setHistoryRecordingSuppressed(true);
  setAutosaveSuspended(true);
  return true;
}

/**
 * Restore the control document, retaining authored scripts and persistent settings, then resume
 * recording and autosaving.
 *
 * Compared before writing, so a preview that changed nothing does not touch the store at all —
 * that keeps `modified` false on a panel the author only looked at.
 */
export function endPreviewRehearsal() {
  if (saved === null) return false;
  const json = saved;
  saved = null;
  let restored = false;
  try {
    // saveSetting is an explicit persistent write, not a rehearsed control edit.
    // The snapshot is a deep clone: mutating today's settings alone cannot update it.
    // Preserve those writes (including deletions) while reverting the visual preview.
    for (const panel of json) {
      const current = get(panels).find(p => p.id === panel.id);
      // The Script Editor mirrors every edit into panel.scripts. Read the panel rather than an
      // open workspace: saving clears its dirty flag, and closing it removes it altogether.
      // Replacing the whole list also preserves deleted scripts instead of resurrecting them.
      if (current && JSON.stringify(panel.scripts ?? []) !== JSON.stringify(current.scripts ?? [])) {
        panel.scripts = JSON.parse(JSON.stringify(current.scripts ?? []));
        // A save during Preview may contain temporary control values. The restored document
        // must remain saveable so a subsequent save writes the base controls with these scripts.
        panel.modified = true;
      }
      if (!current?.scripting?.settings) continue;
      if (JSON.stringify(panel.scripting?.settings) !== JSON.stringify(current.scripting.settings)) {
        panel.scripting ??= {};
        panel.scripting.settings = JSON.parse(JSON.stringify(current.scripting.settings));
        panel.modified = true;
      }
    }
    if (JSON.stringify(get(panels)) !== JSON.stringify(json)) {
      panels.set(json);
      restored = true;
    }
  } catch {
    // A panel that will not round-trip is left as it is: a half-applied restore would be worse
    // than none. The suspensions still lift in the finally below.
  } finally {
    setHistoryRecordingSuppressed(false);
    setAutosaveSuspended(false);
  }
  return restored;
}

/** Drop a rehearsal without restoring — for tests and for teardown paths that own the document. */
export function discardPreviewRehearsal() {
  if (saved === null) return;
  saved = null;
  setHistoryRecordingSuppressed(false);
  setAutosaveSuspended(false);
}

/* ------------------------------------------------------------------------------ keeping */

/** Walk `_children` case-insensitively, as every other path lookup in the runtime does. */
function childAt(node, segments) {
  let current = node;
  for (const segment of segments) {
    const children = current?._children;
    if (!children) return null;
    const key = Object.keys(children).find((k) => k.toLowerCase() === String(segment).toLowerCase());
    if (key === undefined) return null;
    current = children[key];
  }
  return current ?? null;
}

/**
 * The control with this id inside a snapshot's control list, at any depth.
 *
 * A container holds its children at `_children.Children._children`, keyed by name — the same shape
 * the runtime walks when it patches nested transforms.
 */
function findInSnapshot(list, controlId) {
  for (const control of list ?? []) {
    if (String(control?._children?.Core?.id ?? '') === controlId) return control;
    const kids = control?._children?.Children?._children;
    const nested = kids && typeof kids === 'object'
      ? findInSnapshot(Object.values(kids), controlId)
      : null;
    if (nested) return nested;
  }
  return null;
}

/**
 * Keep ONE property: copy its current value into the photograph, so the restore preserves it.
 *
 * `modelPath` is a resolved section path ("Background.Fill.colour"), the same form set() writes.
 * Answers false when there is no rehearsal running, when the control is not in the photograph — a
 * script-generated control never is, and keeping one would strip the mark that lets the next build
 * clear it, so a twin would pile up beside it on every run — or when the path leads nowhere.
 */
export function keepPropertyInRehearsal(controlId, modelPath, value) {
  if (saved === null) return false;
  const id = String(controlId ?? '');
  if (!id) return false;
  const segments = String(modelPath ?? '').split('.').filter(Boolean);
  if (!segments.length) return false;
  for (const panel of saved) {
    const control = findInSnapshot(panel?.controls, id);
    if (!control) continue;
    const leaf = segments[segments.length - 1];
    const parent = childAt(control, segments.slice(0, -1));
    if (!parent) return false;
    const key = Object.keys(parent).find((k) => k.toLowerCase() === leaf.toLowerCase());
    if (key === undefined) return false;   // only a leaf property is keepable
    parent[key] = value;
    return true;
  }
  return false;
}

/**
 * Keep EVERYTHING this preview did: drop the photograph, so there is nothing to put back.
 *
 * The controls a script created are still cleared on stop by the runtime, deliberately — a
 * generated control is minted fresh by the next build, and keeping one would leave a duplicate
 * beside it forever.
 */
export function keepAllInRehearsal() {
  if (saved === null) return false;
  saved = null;
  setHistoryRecordingSuppressed(false);
  setAutosaveSuspended(false);
  return true;
}
