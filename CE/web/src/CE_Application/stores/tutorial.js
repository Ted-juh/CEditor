/**
 * The tutorial running, if one is: which, the step it is on, and the panel it made. The layer over
 * the editor (layout/TutorialOverlay.svelte) draws it; the steps (tutorials/*.js) say what to point
 * at and when a step is done, from the context built here out of the editor's own stores.
 */
import { get, writable } from 'svelte/store';
import { activeEditorTab, activePanel, panels, selectedComponentIds } from './panels.js';
import { scriptDocuments } from './scriptWorkspace.js';
import { panelPreviewSessions, previewModeEnabled } from './interactionPreview.js';
import { setStateEditScopeBase, stateEditScope } from './stateEditScope.js';
import { deviceRoleMappings } from './deviceProfileStores.js';
import { DEFAULT_DEVICE_ROLE } from './deviceConstants.js';
import { flatControls } from '../utils/containment.js';
import { readStoredBool, writeStoredJson } from '../utils/localStorageState.js';
import { buttonTutorial, fillColour, onColour } from '../tutorials/buttonTutorial.js';
import { dockTour } from '../tutorials/dockTour.js';
import { knobValue, synthTutorial } from '../tutorials/synthTutorial.js';
import { manualTutorial } from '../tutorials/manualTutorial.js';
import { scriptTutorial } from '../tutorials/scriptTutorial.js';

export const TUTORIALS = [buttonTutorial, synthTutorial, manualTutorial, scriptTutorial, dockTour];
const OFFERED_KEY = 'conspire.tutorials.offered';

/**
 * null, or { id, index, panelIds (the panels there were before it began), panelId, baseline,
 * visited (the dock's tools opened during the step) }.
 */
export const tutorial = writable(null);

export function tutorialById(id) {
  return TUTORIALS.find((t) => t.id === id) ?? null;
}

export function startTutorial(id = 'button') {
  const def = tutorialById(id);
  if (!def) return false;
  writeStoredJson(OFFERED_KEY, true);
  tutorial.set({ id, index: 0, panelIds: get(panels).map((p) => p.id), panelId: null, baseline: {}, visited: [] });
  enterStep();
  return true;
}

export function leaveTutorial() {
  tutorial.set(null);
}

/** Forward a step: what the step leaves behind first (`after`), then the next one's baseline. */
export function nextStep() {
  const state = get(tutorial);
  const def = state && tutorialById(state.id);
  if (!def) return;
  def.steps[state.index]?.after?.(API);
  if (state.index >= def.steps.length - 1) { leaveTutorial(); return; }
  tutorial.update((s) => ({ ...s, index: s.index + 1 }));
  enterStep();
}

export function backStep() {
  const state = get(tutorial);
  if (!state || state.index <= 0) return;
  tutorial.update((s) => ({ ...s, index: s.index - 1 }));
  enterStep();
}

/** What a step may do to the editor as it ends. */
const API = {
  editButtonItself: () => setStateEditScopeBase(),
};

/** What things were as a step begins, so the step can tell a change the person made. */
function enterStep() {
  const ctx = tutorialContext(() => null);
  const baseline = {
    fill: fillColour(ctx.control),
    on: onColour(ctx.control),
    profileId: ctx.mapping?.profileId ?? '',
    knobValue: knobValue(ctx.knobSession),
    valueScripts: (ctx.scripts ?? []).filter((s) => s?.event === 'onValueChanged').length,
  };
  // A stage of the dock tour counts the tools opened in it, from the one open as it begins.
  tutorial.update((s) => (s ? { ...s, panelId: ctx.panel?.id ?? s.panelId, baseline, visited: [] } : s));
}

/** What the layer saw: the dock's tool open now is one the person has visited. */
export function observeTutorial(ctx) {
  const tab = ctx?.dockTab;
  const state = get(tutorial);
  if (!tab || !state || state.visited?.includes(tab)) return;
  tutorial.set({ ...state, visited: [...(state.visited ?? []), tab] });
}

/**
 * Whether to offer the tutorial: the first time the editor starts, and never again once it has been
 * offered, taken or turned down.
 */
export function shouldOfferTutorial() {
  return !readStoredBool(OFFERED_KEY, false);
}

export function markTutorialOffered() {
  writeStoredJson(OFFERED_KEY, true);
}

/**
 * The context a step's hints and `done` read. `find` is the layer's: it gives the element on screen
 * for a selector, or null.
 */
export function tutorialContext(find) {
  const state = get(tutorial);
  const all = get(panels);
  const known = new Set(state?.panelIds ?? []);
  // The tutorial's panel: the one it settled on, else the first made since it began.
  const panel = all.find((p) => p.id === state?.panelId) ?? all.find((p) => !known.has(p.id)) ?? null;
  const front = get(activePanel);
  // The panel a tutorial works on: the one in front, else, with another kind of tab in front (a
  // profile, the scripts), the panel opened last.
  const work = front ?? all.at(-1) ?? null;
  const selectedIds = get(selectedComponentIds);
  const toggles = flatControls(panel?.controls ?? []).filter((c) => c?._children?.Core?.controlType === 'ToggleButton');
  const control = toggles.find((c) => selectedIds.has(c._children.Core.id)) ?? toggles[0] ?? null;
  const id = control?._children?.Core?.id;
  // A knob on the panel in front, the selected one if several (Connect your synth).
  const knobs = flatControls(work?.controls ?? []).filter((c) => c?._children?.Core?.controlType === 'Knob');
  const knob = knobs.find((c) => selectedIds.has(c._children.Core.id)) ?? knobs[0] ?? null;
  const knobId = knob?._children?.Core?.id;
  const scope = get(stateEditScope);
  const dockTab = find('[data-tour^="dock-tab-"][aria-selected="true"]')?.getAttribute('data-tour')?.slice('dock-tab-'.length) ?? '';
  return {
    panel,
    panelActive: !!panel && front?.id === panel.id,
    anyPanel: !!work,
    dockOpen: !!find('[data-tour-zone="dock"]'),
    dockTab,
    visited: new Set([...(state?.visited ?? []), ...(dockTab ? [dockTab] : [])]),
    control,
    selected: !!id && selectedIds.has(id),
    previewOn: get(previewModeEnabled) === true,
    session: id ? get(panelPreviewSessions)?.[id] ?? null : null,
    stateName: scope?.mode === 'state' ? String(scope.stateName ?? '') : '',
    knob,
    knobSelected: !!knobId && selectedIds.has(knobId),
    knobSession: knobId ? get(panelPreviewSessions)?.[knobId] ?? null : null,
    mapping: get(deviceRoleMappings)?.[DEFAULT_DEVICE_ROLE] ?? null,
    // Your first script: the tab in front, and the scripts of the panel in front.
    tab: get(activeEditorTab) ?? null,
    frontPanelId: work?.id ?? null,
    scripts: get(scriptDocuments).find((doc) => work && String(doc.panelId) === String(work.id))?.scripts ?? work?.scripts ?? [],
    baseline: state?.baseline ?? {},
    find,
  };
}
