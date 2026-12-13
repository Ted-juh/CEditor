// The active panel's control set, as a store, and the one action that changes it.
//
// The set itself is a property of the panel document (`panel.controlSet`, see
// models/controlSets.js), so there is nothing to persist here: this store is a view of the active
// panel for the components that render or inspect colours — CanvasControl resolves references
// against it, the swatches in BackgroundEditor / TextEditor show the colour it gives, and the
// panel card's picker writes through `setActivePanelControlSet`.
//
// The preview surface does NOT read this store. It renders whatever panel it is handed — in the
// Player that is a document the editor's panel list has never seen — so it puts its own panel's
// set into Svelte context under CONTROL_SET_CONTEXT_KEY and CanvasControl prefers that when
// present. One key, two providers, and the editor's canvas and the player agree on what a panel
// looks like.
//
// Where the set comes from: the document's own sets first, then the user's library
// (stores/controlSetLibrary.js), then the built-ins. Choosing a library set copies it into the
// document, so the Player and the build — which have no library — find it there.

import { derived, get, writable } from 'svelte/store';
import { activePanel, panels, updatePanel } from './panels.js';
import { controlSetLibrary, carryControlSetInDocument, documentControlSets } from './controlSetLibrary.js';
import { DEFAULT_CONTROL_SET_ID, controlSetForPanel, getControlSet, normalizeControlSet, resolveColourLiteral } from '../models/controlSets.js';
import { applyControlSetChoices } from '../utils/controlSetApply.js';
import { ownLookControl, resetToSetPatch } from '../models/controlSetOwnership.js';
import { formAsPartsPatch, formAsPartsRecipe } from '../models/formAsParts.js';
import { applyControlPatchesById, replaceControlsById } from './controls.js';
import { crossfaderAsPartsPatch } from '../models/crossfaderFormParts.js';
import { ribbonAsPartsPatch } from '../models/ribbonFormParts.js';
import { RIBBON_DEVICE_PARTS, RIBBON_DEVICE_TYPES } from '../models/ribbonDeviceParts.js';
import { CROSSFADER_DEVICE_PARTS } from '../models/crossfaderDeviceParts.js';
import { findControlById, flatControls } from '../utils/containment.js';
import { DEFAULT_PANEL_COLOUR } from '../utils/backgroundCSS.js';
import { customComponentLibrary } from './customComponentLibrary.js';
import { panelPreviewSessions } from './interactionPreview.js';
import { SET_COMPONENT_KINDS, applySetComponentPlan, planSetComponents, repointSetComponentExports, setPlacementOf } from '../utils/setLibraryComponents.js';
import { liveValuePatch, readLiveValue } from '../scripting/liveValue.js';

export { CONTROL_SET_CONTEXT_KEY, CONTROL_SET_LAMP_CONTEXT_KEY, CONTROL_SET_SOURCES_CONTEXT_KEY } from '../models/controlSets.js';

export const activeControlSet = derived(
  [activePanel, controlSetLibrary],
  ([$panel, $library]) => controlSetForPanel($panel, $library),
);

/** Where a set pinned to one control of the active panel is found: its own sets, then the library. */
export const controlSetSources = derived(
  [documentControlSets, controlSetLibrary],
  ([$document, $library]) => ({ document: $document, library: $library }),
);

/**
 * Point the active panel at a set by id. A library set is copied into the document as it is
 * chosen; a built-in is not (every build has it). An id this build does not know is kept as
 * written, so a file that names a set the reader lacks still says which one it wanted.
 */
export function setActivePanelControlSet(id) {
  const panel = get(activePanel);
  if (!panel) return;
  const normalized = normalizeControlSet(id);
  const inDocument = getControlSet(normalized.id, { document: panel.controlSets });
  if (!inDocument) {
    const fromLibrary = getControlSet(normalized.id, { library: get(controlSetLibrary) });
    // Only a library set needs carrying: getControlSet falls through to the built-ins, so a
    // built-in id resolves here too and must not be copied into every file that picks it.
    if (fromLibrary && get(controlSetLibrary).some((set) => set.id === fromLibrary.id)) {
      carryControlSetInDocument(fromLibrary);
    }
  }
  updatePanel(panel.id, { controlSet: normalized });
}

/** Set a known panel's visual language, including while the Settings tab is in front. */
export function setPanelControlSet(panelId, id) {
  const panel = get(panels).find((entry) => entry.id === panelId);
  if (!panel) return false;
  const normalized = normalizeControlSet(id);
  const librarySet = get(controlSetLibrary).find((set) => set.id === normalized.id);
  const carried = librarySet
    ? [librarySet, ...(panel.controlSets ?? []).filter((set) => set.id !== librarySet.id)]
    : panel.controlSets;
  updatePanel(panel.id, { controlSet: normalized, controlSets: carried });
  return true;
}

/**
 * The Apply window (layout/ApplyControlSetDialog.svelte): `{ panelId, setId }` while it is open.
 * Every place a set is applied asks through here, so the choice of what changes is offered once,
 * the same everywhere: Settings › Control Sets, its template gallery and the panel's own Set.
 */
export const controlSetApplyRequest = writable(null);

export function requestControlSetApply(setId, panelId = get(activePanel)?.id) {
  if (!panelId || !setId) return false;
  controlSetApplyRequest.set({ panelId, setId: String(setId) });
  return true;
}

/**
 * Apply `setId` to the panel as chosen (utils/controlSetApply.js): one store write, one undo step.
 * A library set is carried into the document, as choosing it always did.
 */
export function applyControlSetWithChoices(panelId, setId, choices = {}) {
  const panel = get(panels).find((entry) => entry.id === panelId);
  if (!panel) return false;
  const library = get(controlSetLibrary);
  const newRef = normalizeControlSet(setId);
  const librarySet = library.find((set) => set.id === newRef.id);
  const oldSetId = String(panel.controlSet?.id ?? DEFAULT_CONTROL_SET_ID);
  const oldSet = getControlSet(oldSetId, { document: panel.controlSets, library });
  const newSet = getControlSet(newRef.id, { document: panel.controlSets, library });
  const applied = applyControlSetChoices(panel, newRef, choices, { oldSetId, oldSet, newSet, defaultPanelColour: DEFAULT_PANEL_COLOUR });
  // The families the set names a library component for (utils/setLibraryComponents.js): copies
  // placed where those controls are, and copies an earlier set placed put back, in the same write.
  const sessions = get(panelPreviewSessions) ?? {};
  const live = new Map(flatControls(panel.controls ?? []).map((control) => [String(control?._children?.Core?.id ?? ''), liveValueOfControl(control, sessions)]));
  const plan = planSetComponents(panel, librarySet ?? newSet, customComponentLibrary.snapshot(), choices);
  const components = applySetComponentPlan(applied.controls, plan, { skip: choices.skipComponents ?? new Set(), setId: newRef.id });
  if (components.changed.length) {
    // A copy's channel holds the value its control showed, as Create Component from Selection does,
    // so it starts where the control was whatever reseeds its session.
    const placedById = new Map(flatControls(components.controls).map((control) => [String(control?._children?.Core?.id ?? ''), control]));
    for (const { id, type, to } of components.changed) {
      const channel = to ? placedById.get(id)?._children?.ValueChannels?._children?.[to] : null;
      if (channel && live.get(id) !== undefined && SET_COMPONENT_KINDS[type] !== 'display') channel.currentValue = live.get(id);
    }
    applied.controls = components.controls;
    const exportParameters = repointSetComponentExports(panel.exportParameters, components.changed);
    if (exportParameters) applied.exportParameters = exportParameters;
  }
  const controlSets = librarySet
    ? [librarySet, ...(panel.controlSets ?? []).filter((set) => set.id !== librarySet.id)]
    : panel.controlSets;
  // The old set stays in the document while a control is pinned to it, so a library set pinned
  // here still resolves where the library is not (the Player, the build).
  const oldLibrarySet = library.find((set) => set.id === oldSetId);
  const carried = oldLibrarySet && !(controlSets ?? []).some((set) => set.id === oldSetId)
    ? [...(controlSets ?? []), oldLibrarySet]
    : controlSets;
  const { id: _id, ...patch } = { ...applied, controlSets: carried };
  // updatePanel merges, so a field the choices took away has to be written as gone.
  for (const key of ['bgFollowsSet', 'surfaceMaterial']) if (!(key in patch)) patch[key] = undefined;
  updatePanel(panel.id, patch);
  // Each changed control keeps showing the value it showed: a copy holds it in its channel, a
  // control put back in its own session value. Written straight to the sessions: the set is often
  // applied from Settings › Control Sets, where the active tab is not this panel, and the session
  // update that settles links looks its controls up in the active one.
  if (components.changed.length) {
    const byId = new Map(flatControls(components.controls).map((control) => [String(control?._children?.Core?.id ?? ''), control]));
    const patches = components.changed.flatMap(({ id, type, to }) => {
      const value = live.get(id);
      const control = byId.get(id);
      // A meter shows a value something else sends it; it has none of its own to carry.
      if (value === undefined || !control || SET_COMPONENT_KINDS[type] === 'display') return [];
      if (to) return [[id, { valueOverrideEnabled: false, currentValueOverrideEnabled: false, customValues: { [to]: value } }]];
      return [[id, { customValues: {}, ...liveValuePatch(value, control) }]];
    });
    if (patches.length) {
      panelPreviewSessions.update((sessions) => {
        const next = { ...(sessions ?? {}) };
        for (const [id, patch] of patches) next[id] = { ...(next[id] ?? {}), ...patch };
        return next;
      });
    }
  }
  return true;
}

/** What a control shows now: a copy a set placed, its channel's value; any other, its own value. */
function liveValueOfControl(control, sessions) {
  const placement = setPlacementOf(control);
  try {
    return placement
      ? readLiveValue(sessions, control, `ValueChannels.${placement.channel}.currentValue`)
      : readLiveValue(sessions, control);
  } catch {
    return undefined;
  }
}

// --- A look the set decides, made the control's own, and handed back (models/controlSetOwnership.js)

function activePanelAndSet() {
  const panel = get(activePanel);
  if (!panel) return null;
  const library = get(controlSetLibrary);
  return { panel, library, set: controlSetForPanel(panel, library), sources: { document: panel.controlSets ?? [], library } };
}

/**
 * Make the look their set draws the controls' own: a set switch no longer changes them. With
 * `keepColourRoles` their colours still follow the set's colours. One store write, one undo step.
 * Returns how many controls changed.
 */
export function makeControlLookOwn(ids, { keepColourRoles = false } = {}) {
  const context = activePanelAndSet();
  if (!context) return 0;
  const replacements = new Map();
  for (const id of ids ?? []) {
    const control = findControlById(context.panel.controls, id);
    if (!control?._children?.Core) continue;
    replacements.set(id, ownLookControl(control, context.set, context.sources, { keepColourRoles, extraSets: context.library }));
  }
  replaceControlsById(replacements, context.panel.id);
  return replacements.size;
}

/**
 * Hand a look back to the set: `paths` of one control, or with no paths every property the set
 * could decide, for each control. One store write, one undo step.
 */
export function resetControlLookToSet(ids, paths = null) {
  const context = activePanelAndSet();
  if (!context) return 0;
  const patches = new Map();
  for (const id of ids ?? []) {
    const control = findControlById(context.panel.controls, id);
    if (!control?._children?.Core) continue;
    const patch = resetToSetPatch(control, paths, { extraSets: [context.set, ...context.library] });
    if (Object.keys(patch).length) patches.set(id, patch);
  }
  applyControlPatchesById(patches, context.panel.id);
  return patches.size;
}

/**
 * Draw `form` on the controls `ids` with their own parts (models/knobFormParts.js for a knob,
 * models/buttonFormParts.js for a button or switch) rather than by name: what choosing a form that
 * is parts now does, and Convert to Parts on a control that names one. The values are pinned, so
 * the panel's set does not draw over those equal to a control's factory values; a button's parts
 * the form does not use are turned off. One store write, one undo step. Returns how many changed.
 */
export function applyFormAsParts(ids, form) {
  const context = activePanelAndSet();
  if (!context) return 0;
  const patches = new Map();
  for (const id of ids ?? []) {
    const control = findControlById(context.panel.controls, id);
    const patch = formAsPartsPatch(control, form, context.set);
    if (patch) patches.set(id, patch);
  }
  applyControlPatchesById(patches, context.panel.id, { pin: true });
  return patches.size;
}

export { formAsPartsRecipe };

/**
 * Convert to Parts on crossfaders: each one's handle style, groove, handle size, gain bars and
 * colours written as its own parts (models/crossfaderFormParts.js), pinned, in one undo step.
 */
export function applyCrossfaderAsParts(ids) {
  const context = activePanelAndSet();
  if (!context) return 0;
  const patches = new Map();
  for (const id of ids ?? []) {
    const control = findControlById(context.panel.controls, id);
    if (String(control?._children?.Core?.controlType ?? '') !== 'Crossfader') continue;
    patches.set(id, crossfaderAsPartsPatch(control));
  }
  applyControlPatchesById(patches, context.panel.id, { pin: true });
  return patches.size;
}

/**
 * Convert to Parts on ribbons, pitch wheels and mod wheels: each one's style, indicator size and
 * colours written as its own parts (models/ribbonFormParts.js), pinned, in one undo step.
 */
export function applyRibbonAsParts(ids) {
  const context = activePanelAndSet();
  if (!context) return 0;
  const patches = new Map();
  for (const id of ids ?? []) {
    const control = findControlById(context.panel.controls, id);
    if (!RIBBON_DEVICE_TYPES.has(String(control?._children?.Core?.controlType ?? ''))) continue;
    patches.set(id, ribbonAsPartsPatch(control));
  }
  applyControlPatchesById(patches, context.panel.id, { pin: true });
  return patches.size;
}

/** The ribbons drawn by their style and fields again: every one of their parts off. */
export function turnOffRibbonParts(ids) {
  const context = activePanelAndSet();
  if (!context) return 0;
  const patches = new Map();
  for (const id of ids ?? []) {
    const control = findControlById(context.panel.controls, id);
    if (!RIBBON_DEVICE_TYPES.has(String(control?._children?.Core?.controlType ?? ''))) continue;
    patches.set(id, Object.fromEntries(RIBBON_DEVICE_PARTS.map((name) => [`Parts.${name}.visible`, false])));
  }
  applyControlPatchesById(patches, context.panel.id, { pin: true });
  return patches.size;
}

/** The crossfaders drawn by their handle style and fields again: every one of their parts off. */
export function turnOffCrossfaderParts(ids) {
  const context = activePanelAndSet();
  if (!context) return 0;
  const patches = new Map();
  for (const id of ids ?? []) {
    const control = findControlById(context.panel.controls, id);
    if (String(control?._children?.Core?.controlType ?? '') !== 'Crossfader') continue;
    patches.set(id, Object.fromEntries(CROSSFADER_DEVICE_PARTS.map((name) => [`Parts.${name}.visible`, false])));
  }
  applyControlPatchesById(patches, context.panel.id, { pin: true });
  return patches.size;
}

/** The knob form as parts: applyFormAsParts, kept by its first name. */
export const applyKnobFormAsParts = applyFormAsParts;
