import { writable, derived, get } from 'svelte/store';
import { selectedControl } from './controls.js';
import { panels, resolvedActivePanelId, selectedComponentId } from './panels.js';
import { setDebugDock } from './debugDock.js';
import { beginPreviewRehearsal, endPreviewRehearsal } from './previewRehearsal.js';
import { resolveInteractiveControl, serializeInteractionRuntime, resolveInteractionContext } from '../utils/interactionRuntime.js';
import { dependsOnId, dependsResetOnChange, visibleChoiceRows, firstDependentValue, sortDependentControls } from '../utils/dependentChoices.js';
import { getNextEnumValue } from '../utils/enumBehavior.js';
import { findExclusiveSelectGroupControls, isExclusiveSelectBehavior } from '../utils/selectGroupUtils.js';
import { normalizeCustomChannelValue, seedCustomValues } from '../utils/customComponentInteraction.js';
import { syncCustomArpeggiatorValues } from '../utils/customComponentArpeggiator.js';
import { applyPanelCustomLinkRoutes } from '../utils/panelCustomComponentLinks.js';
import { applyPanelValueRoutes } from '../utils/routeSessions.js';
import { flatControls } from '../utils/containment.js';
import { choiceSelection, selectedChoiceKeys } from '../utils/choiceGroupLayout.js';
import { isSliderBehavior, getSliderActiveHandle } from '../utils/sliderBehavior.js';
import { listboxDefaultSelectedValues } from '../utils/listboxLayout.js';

/**
 * Every control in the panel, containers included.
 *
 * The session map is rebuilt from a control LIST, and anything absent from that list is dropped —
 * so being handed only the top-level controls silently deleted the session of everything inside a
 * Group. It deleted them mid-gesture: pressing a nested pad wrote pressed=true, the resulting
 * re-render synced the sessions, and the pad\'s entry vanished while the finger was still down.
 * The runtime diffs this map to raise onPointerUp, and you cannot diff a key that is not there,
 * so the release never fired at all. Flattening here rather than at each call site is deliberate —
 * a caller that forgets is exactly how this happened.
 */
const allControls = (controls) => flatControls(Array.isArray(controls) ? controls : []);

// Session patches arrive on every hardware value and gesture frame. Flattening the panel tree and
// rebuilding the id map for each batch made that hot path allocate O(panel size) even when one
// fader changed. Panel edits replace the root controls array, so its identity is the document
// revision and is a safe WeakMap key (the same contract used by deviceBindingSync's binding index).
const controlIndexes = new WeakMap();
const EMPTY_CONTROL_INDEX = { controls: [], byId: new Map() };
function controlIndex(controls) {
  if (!Array.isArray(controls)) return EMPTY_CONTROL_INDEX;
  let index = controlIndexes.get(controls);
  if (index) return index;
  const flattened = allControls(controls);
  index = {
    controls: flattened,
    byId: new Map(flattened.map(control => [getControlId(control), control])),
  };
  controlIndexes.set(controls, index);
  return index;
}

const DEFAULT_SESSION = {
  enabled: true,
  hover: false,
  pressed: false,
  focused: false,
  dragging: false,
  disabled: false,
  pending: false,
  executed: false,
  // Repeats while held (momentary/repeating). A COUNTER, not a flag: two fires 120 ms apart patch
  // the same `executed: true` and shallowEqualSession would swallow the second, so the only way a
  // consumer can tell one repeat from the next is a number that goes up.
  repeatCount: 0,
  checked: false,
  mixed: false,
  valueOverrideEnabled: false,
  valueOverride: 0,
  startValueOverrideEnabled: false,
  startValueOverride: 0,
  currentValueOverrideEnabled: false,
  currentValueOverride: 0,
  endValueOverrideEnabled: false,
  endValueOverride: 0,
  activeHandle: 'current',
  valueInputActive: false,
  valueInputRole: 'current',
  valueInputBuffer: '',
  animationsEnabled: true,
  autoDebug: false,
  reducedMotion: false,
  highContrast: false,
  inputModality: 'pointer',
  customValues: {},
  customNormalizedValue: 0,
  activeCustomBehavior: '',
  activeCustomHitZone: '',
  hoveredCustomBehavior: '',
  hoveredCustomHitZone: '',
  // Panel knobs carried by a component keep a focus flag EACH, as they did as controls
  // (utils/sliderControlPart.js): which of its zones are focused, and which one has "DOM focus".
  focusedCustomHitZones: [],
  domFocusCustomHitZone: '',
};

export const interactionPreviewSessions = writable({});
export const previewModeEnabled = writable(false);
export const panelPreviewDebugEnabled = writable(false);
export const panelPreviewSessions = writable({});
export const previewInspectedControlId = writable('');

export function getDefaultInteractionPreviewSession() {
  return { ...DEFAULT_SESSION, customValues: {} };
}

export function createInteractionPreviewSession(control = null) {
  const next = getDefaultInteractionPreviewSession();
  if (String(control?._children?.Core?.controlType ?? '') === 'CustomComponent') {
    next.customValues = seedCustomValues(control);
    const channels = control?._children?.ValueChannels?._children ?? {};
    const mainChannel = channels.mainValue ?? Object.values(channels)[0] ?? null;
    next.customNormalizedValue = normalizeCustomChannelValue(mainChannel, next.customValues?.[mainChannel?.name ?? 'mainValue']);
  }
  const behavior = control?._children?.Behavior ?? null;
  if (behavior?.buttonType === 'listbox' && control?._children?.Listbox?.multiSelect === true) {
    next.listboxSelected = listboxDefaultSelectedValues(control);
  }
  if (String(behavior?.valueType ?? '') === 'bool' || String(behavior?.family ?? '') === 'select') {
    next.checked = behavior?.defaultValue === true;
  }
  if (isSliderBehavior(behavior)) {
    next.activeHandle = getSliderActiveHandle(behavior);
    next.valueInputRole = next.activeHandle;
  }
  // Two-value range spinner starts with the low (start) field active.
  if (String(behavior?.family ?? '') === 'range'
    && String(behavior?.role ?? '') === 'spinbox'
    && String(behavior?.valueMode ?? 'single') === 'range') {
    next.activeHandle = 'start';
    next.valueInputRole = 'start';
  }
  return next;
}

function shallowEqualSession(left, right) {
  if (left === right) return true;
  if (!left || !right) return false;

  const keys = new Set([...Object.keys(left), ...Object.keys(right)]);
  for (const key of keys) {
    if (left[key] !== right[key]) return false;
  }
  return true;
}

function getControlId(control) {
  return String(control?._children?.Core?.id ?? '');
}

// Cascading selectors: after any session change, keep every dependent list in
// sync with its parent selector. Each child stores the parent's current value
// in `dependsParentValue`; when that changes, the child's selection is reset to
// the first row visible under the new parent value (unless it opted out via
// dependsResetOnChange, in which case a still-visible pick is kept). This runs
// alongside applyPanelCustomLinkRoutes on every panel-preview session update.
export function applyPanelDependentChoices(controls = [], sessions = {}) {
  const controlList = sortDependentControls(controls);
  const byId = new Map(controlList.map((control) => [getControlId(control), control]));
  let nextSessions = sessions ?? {};
  let changed = false;

  for (const child of controlList) {
    const parentId = dependsOnId(child);
    if (!parentId) continue;
    const childId = getControlId(child);
    if (!childId || parentId === childId) continue;
    const parent = byId.get(parentId);
    if (!parent) continue;

    const parentValue = String(resolveInteractionContext(parent, nextSessions?.[parentId] ?? {})?.valueRaw ?? '');
    const childSession = nextSessions?.[childId] ?? {};
    const storedParentValue = childSession.dependsParentValue;
    if (storedParentValue !== undefined && String(storedParentValue) === parentValue) continue; // unchanged

    const rows = child?._children?.Value?.rows ?? [];
    const patch = { dependsParentValue: parentValue };
    // Is the child's current pick still visible under the new parent value?
    const currentValue = String(resolveInteractionContext(child, childSession)?.valueRaw ?? '');
    const stillVisible = visibleChoiceRows(rows, parentValue, parentId)
      .some((row) => row?.isHeader !== true && row?.enabled !== false
        && String(row.internalValue ?? row.id ?? '') === currentValue);

    if (dependsResetOnChange(child) || !stillVisible) {
      patch.valueOverrideEnabled = true;
      patch.valueOverride = firstDependentValue(rows, parentValue, parentId);
      patch.listboxSelected = child?._children?.Listbox?.multiSelect === true && patch.valueOverride !== ''
        ? [String(patch.valueOverride)] : [];
      patch.listboxPending = '';
      patch.listboxScrollTop = 0;
      patch.listboxNowPlaying = '';
    }

    nextSessions = { ...nextSessions, [childId]: { ...childSession, ...patch } };
    changed = true;
  }

  return changed ? nextSessions : sessions;
}

// Route custom-component links, settle the panel's value routes, then reconcile dependent
// (cascading) selectors.
//
// VALUE ROUTES RUN HERE for the same reason custom links do: a route is a function of the sessions,
// so applying it inside the update needs no trigger, no re-entrancy guard and no frame budget. The
// alternative was a store action called on every source change, which would have re-entered the
// update it was called from. `panel` is optional so `createPreviewSessionsMap` can build a fresh map
// before there is one — a panel with no sessions has no route sources to read, so there is nothing
// to settle on that path anyway.
function applyPanelSessionEffects(controls, sessions, panel = null) {
  const linked = applyPanelCustomLinkRoutes(controls, sessions);
  const routed = panel ? applyPanelValueRoutes(panel, linked) : linked;
  return applyPanelDependentChoices(controls, routed);
}

// The editor's active panel lives in stores/panels. The exported Player deliberately owns its
// panel as local Svelte state instead, but it uses this same session engine. Let that entry point
// provide its current panel so links, value routes, cascading choices and control-aware patches do
// not silently disappear just because there is no editor tab behind the window.
let previewPanelProvider = null;

export function setInteractionPreviewPanelProvider(provider = null) {
  previewPanelProvider = typeof provider === 'function' ? provider : null;
}

function getActivePanel() {
  if (previewPanelProvider) {
    try {
      const provided = previewPanelProvider();
      if (provided) return provided;
    } catch {
      // A provider is view-owned; fall back to the editor store while it is being torn down.
    }
  }
  const activePanelId = get(resolvedActivePanelId);
  if (activePanelId == null) return null;
  return get(panels).find((entry) => entry.id === activePanelId) ?? null;
}

function getActivePanelControlById(controlId = '') {
  if (!controlId) return null;
  return allControls(getActivePanel()?.controls).find((control) => getControlId(control) === controlId) ?? null;
}

function getEnabledValueRows(control) {
  const rows = control?._children?.Value?.rows;
  return Array.isArray(rows) ? rows.filter((row) => row?.enabled !== false) : [];
}

/**
 * Whether an on/off control is on in Preview: what its session holds, and the control's default only
 * before it has one. A session starts at the default (createInteractionPreviewSession) and keeps what
 * has happened since, so the default cannot be asked again: read as "on, or made to start on", a
 * toggle that starts on read as on after it was switched off, and each click switched it off again.
 * The drawing reads it this way already (interactionRuntime.js).
 */
export function previewSwitchOn(behavior, session = null) {
  if (typeof session?.checked === 'boolean') return session.checked;
  const onOff = String(behavior?.valueType ?? '') === 'bool' || String(behavior?.family ?? '') === 'select';
  return onOff && behavior?.defaultValue === true;
}

function currentPreviewBoolValue(control, session = null) {
  if (session?.valueOverrideEnabled === true) return session?.valueOverride === true;
  return previewSwitchOn(control?._children?.Behavior ?? null, session);
}

function createPreviewSessionsMap(controls = []) {
  const controlList = allControls(controls);
  const sessions = controlList.reduce((nextSessions, control) => {
    const controlId = getControlId(control);
    if (!controlId) return nextSessions;
    nextSessions[controlId] = createInteractionPreviewSession(control);
    return nextSessions;
  }, {});
  return applyPanelSessionEffects(controlList, sessions, getActivePanel());
}

export function updateInteractionPreviewSession(controlId, patch = {}) {
  if (!controlId) return;
  interactionPreviewSessions.update((current) => {
    const previousSession = {
      ...DEFAULT_SESSION,
      ...(current[controlId] ?? {}),
    };
    const nextSession = {
      ...previousSession,
      ...patch,
    };

    if (shallowEqualSession(previousSession, nextSession)) {
      return current;
    }

    const nextSessions = {
      ...current,
      [controlId]: nextSession,
    };
    const panel = getActivePanel();
    return applyPanelSessionEffects(allControls(panel?.controls), nextSessions, panel);
  });
}

export function resetInteractionPreviewSession(controlId) {
  if (!controlId) return;
  interactionPreviewSessions.update((current) => ({
    ...current,
    [controlId]: { ...DEFAULT_SESSION },
  }));
}

export function removeInteractionPreviewSession(controlId) {
  if (!controlId) return;
  interactionPreviewSessions.update((current) => {
    const next = { ...current };
    delete next[controlId];
    return next;
  });
}

// The runtime supplies its asynchronous Close work; document rollback must follow it.
let previewStopBarrier = null;
let previewStopPending = null;
let previewRequested = false;
export function setPreviewStopBarrier(callback) { previewStopBarrier = callback; }

export function setPreviewModeEnabled(enabled) {
  previewRequested = enabled === true;
  if (previewStopPending) return previewStopPending;
  const nextEnabled = enabled === true;
  const wasEnabled = get(previewModeEnabled) === true;

  // Photograph the document BEFORE anything runs against it: the runtime's subscriber fires
  // synchronously inside .set(), and onPanelBuild creates controls the moment it does.
  if (nextEnabled && !wasEnabled) {
    beginPreviewRehearsal();
    // Seed before the preview mounts. Missing SvelteMap keys subscribe to its
    // entire key set; adding hundreds afterwards invalidates the whole surface
    // once per insertion instead of once for the transition.
    syncPanelPreviewSessions(getActivePanel()?.controls ?? []);
  }

  previewModeEnabled.set(nextEnabled);

  if (!nextEnabled) {
    const finish = () => {
      panelPreviewDebugEnabled.set(false);
      panelPreviewSessions.set({});
      previewInspectedControlId.set('');
      endPreviewRehearsal();
    };
    const barrier = wasEnabled ? previewStopBarrier?.() : null;
    if (barrier && typeof barrier.then === 'function') {
      previewStopPending = Promise.resolve(barrier).finally(() => {
        finish();
        previewStopPending = null;
        // A quick restart waits for Close and rollback instead of resetting the new run.
        if (previewRequested) setPreviewModeEnabled(true);
      });
      return previewStopPending;
    }
    finish();
  }
}

export function togglePreviewMode() {
  setPreviewModeEnabled(!get(previewModeEnabled));
}

export function setPreviewInspectedControlId(controlId = '') {
  const nextId = String(controlId ?? '');
  if (get(previewInspectedControlId) === nextId) return;
  previewInspectedControlId.set(nextId);
}

// The session each control object was left with by the last sync. The editor syncs at every write to
// the panel in Preview (EditorCanvas), and a control that was not written is the same object, its
// session the one the sync left: merging and comparing it again found nothing, for every control on
// the panel at every value a script wrote (37 ms of every 4.6 s under a hand on Storm's sky).
const syncedSessions = new WeakMap();

export function syncPanelPreviewSessions(controls = []) {
  const controlList = allControls(controls);

  const current = get(panelPreviewSessions);
  const next = {};
  let changed = false;

  for (const control of controlList) {
    const controlId = getControlId(control);
    if (!controlId) continue;

    const previousSession = current?.[controlId];
    if (previousSession && control && typeof control === 'object' && syncedSessions.get(control) === previousSession) {
      next[controlId] = previousSession;
      continue;
    }
    const nextSession = previousSession
      ? { ...createInteractionPreviewSession(control), ...previousSession }
      : createInteractionPreviewSession(control);

    const unchanged = previousSession && shallowEqualSession(previousSession, nextSession);
    next[controlId] = unchanged ? previousSession : nextSession;
    if (control && typeof control === 'object') syncedSessions.set(control, next[controlId]);
    if (!unchanged) {
      changed = true;
    }
  }

  const currentKeys = Object.keys(current ?? {});
  if (currentKeys.length !== Object.keys(next).length) changed = true;
  const routed = applyPanelSessionEffects(controlList, next, getActivePanel());
  if (changed || routed !== next) panelPreviewSessions.set(routed);
}

export function updatePanelPreviewSession(controlId, patch = {}) {
  if (!controlId) return;
  updatePanelPreviewSessions([{ controlId, patch }]);
}

/** Apply a received parameter block atomically, settling links and scripts once. */
export function updatePanelPreviewSessions(patches = []) {
  if (!patches.length) return;
  const panel = getActivePanel();
  const { controls, byId } = controlIndex(panel?.controls);
  const current = get(panelPreviewSessions);
  let nextSessions = current;
  for (const { controlId, patch = {} } of patches) {
    if (!controlId) continue;
    const control = byId.get(controlId) ?? null;
    const previousSession = {
      ...createInteractionPreviewSession(control),
      ...(nextSessions?.[controlId] ?? {}),
    };
    const nextPatch = patch?.customValues
      ? {
        ...patch,
        customValues: syncCustomArpeggiatorValues(control, {
          ...(previousSession.customValues ?? {}),
          ...(patch.customValues ?? {}),
        }),
      }
      : patch;
    const nextSession = {
      ...previousSession,
      ...nextPatch,
    };

    // Merging an identical channel value must not give every fader a new
    // session. Native MIDI replies carry the whole cached device state.
    if (shallowEqualSession(previousSession.customValues, nextSession.customValues)) {
      nextSession.customValues = previousSession.customValues;
    }
    if (shallowEqualSession(previousSession, nextSession)) continue;
    if (nextSessions === current) nextSessions = { ...current };
    nextSessions[controlId] = nextSession;
  }

  // writable.update(() => current) still NOTIFIES for object values in Svelte.
  // Don't publish at all when the device repeats values we already display.
  if (nextSessions !== current) {
    panelPreviewSessions.set(applyPanelSessionEffects(controls, nextSessions, panel));
  }
}

/**
 * Restore complete session records for a bounded set of controls.
 *
 * Snapshot undo needs exact replacement rather than patch merging: an untouched parameter has no
 * override at all, and merging the later override back into that session would make Undo display
 * the random value again. `exists: false` preserves that absence too.
 */
export function restorePanelPreviewSessionEntries(entries = {}) {
  const panel = getActivePanel();
  const { controls } = controlIndex(panel?.controls);
  const current = get(panelPreviewSessions) ?? {};
  let next = current;

  for (const [controlId, entry] of Object.entries(entries ?? {})) {
    if (!controlId) continue;
    if (next === current) next = { ...current };
    if (entry?.exists === false) delete next[controlId];
    else next[controlId] = entry?.session ?? {};
  }

  if (next !== current) panelPreviewSessions.set(applyPanelSessionEffects(controls, next, panel));
}

export function resetPanelPreviewSessions(controls = []) {
  panelPreviewSessions.set(createPreviewSessionsMap(controls));
}

export function resetPanelPreviewSession(controlId) {
  const control = getActivePanelControlById(controlId);
  if (!control) return;
  updatePanelPreviewSession(controlId, createInteractionPreviewSession(control));
}

export function commitPanelPreviewSelectAction(controlId, options = {}) {
  const control = getActivePanelControlById(controlId);
  if (!control) return null;

  const behavior = control?._children?.Behavior ?? null;
  if (String(behavior?.family ?? '') !== 'select') return null;

  const role = String(behavior?.role ?? '');
  const buttonType = String(behavior?.buttonType ?? '');
  const valueType = String(behavior?.valueType ?? '');
  const requestedValue = String(options?.value ?? '').trim();
  const currentSession = {
    ...createInteractionPreviewSession(control),
    ...(get(panelPreviewSessions)?.[controlId] ?? {}),
  };

  if (isExclusiveSelectBehavior(behavior)) {
    const groupedControls = findExclusiveSelectGroupControls(getActivePanel()?.controls ?? [], controlId);
    const nextSessions = { ...(get(panelPreviewSessions) ?? {}) };

    for (const groupedControl of groupedControls) {
      const groupedControlId = getControlId(groupedControl);
      if (!groupedControlId) continue;

      nextSessions[groupedControlId] = {
        ...createInteractionPreviewSession(groupedControl),
        ...(nextSessions[groupedControlId] ?? {}),
        checked: groupedControlId === controlId,
        mixed: false,
        valueOverrideEnabled: false,
      };
    }

    const panel = getActivePanel();
    panelPreviewSessions.set(applyPanelSessionEffects(allControls(panel?.controls), nextSessions, panel));
    return {
      checked: true,
      mixed: false,
      valueOverrideEnabled: false,
    };
  }

  if (buttonType === 'radio' || role === 'radio') {
    const valueRows = getEnabledValueRows(control);
    const currentValues = currentSession.valueOverrideEnabled === true
      ? (Array.isArray(currentSession.valueOverride) ? currentSession.valueOverride : [currentSession.valueOverride])
      : [...selectedChoiceKeys(valueRows, behavior)];
    // An activation with no option named (an older caller, a key with nothing focused) acts on the
    // option chosen last, or on the default when nothing is chosen. A named option that is not
    // there (a click between two) changes nothing: it used to choose the default.
    const named = Object.prototype.hasOwnProperty.call(options, 'value');
    const chosenLast = [...currentValues].reverse().find((value) => value !== '' && value != null);
    const target = named ? requestedValue : String(chosenLast ?? [...selectedChoiceKeys(valueRows, behavior)][0] ?? '');
    const { matched, value } = choiceSelection({ behavior, valueRows, selectedValues: currentValues, requestedValue: target });
    if (!matched) return null;

    const patch = {
      checked: false,
      mixed: false,
      valueOverrideEnabled: true,
      valueOverride: value,
    };
    updatePanelPreviewSession(controlId, patch);
    return patch;
  }

  if (buttonType === 'combobox') {
    const valueRows = getEnabledValueRows(control);
    if (!valueRows.length) return null;

    const currentValue = currentSession?.valueOverrideEnabled === true
      ? currentSession?.valueOverride
      : behavior?.defaultValue;
    const nextRow = valueRows.find((row) => String(row?.internalValue ?? row?.id ?? '') === requestedValue)
      ?? valueRows.find((row) => String(row?.internalValue ?? row?.id ?? '') === String(currentValue ?? ''))
      ?? valueRows.find((row) => row?.selectedByDefault === true)
      ?? valueRows[0]
      ?? null;
    if (!nextRow) return null;

    const patch = {
      checked: false,
      mixed: false,
      valueOverrideEnabled: true,
      valueOverride: nextRow?.internalValue ?? nextRow?.id ?? '',
    };
    updatePanelPreviewSession(controlId, patch);
    return patch;
  }

  if (buttonType === 'cyclic') {
    const valueRows = getEnabledValueRows(control);
    if (!valueRows.length) return null;

    const currentValue = currentSession?.valueOverrideEnabled === true
      ? currentSession?.valueOverride
      : (behavior?.defaultValue ?? valueRows[0]?.internalValue ?? valueRows[0]?.id);
    const currentIndex = Math.max(
      0,
      valueRows.findIndex((row) => String(row?.internalValue ?? row?.id) === String(currentValue ?? ''))
    );
    const nextIndex = currentIndex >= valueRows.length - 1
      ? (behavior?.wrapBehavior === false ? currentIndex : 0)
      : currentIndex + 1;
    const nextRow = valueRows[nextIndex] ?? valueRows[0];

    const patch = {
      valueOverrideEnabled: true,
      valueOverride: nextRow?.internalValue ?? nextRow?.id ?? '',
    };
    updatePanelPreviewSession(controlId, patch);
    return patch;
  }

  if (valueType === 'enum') {
    const values = Array.isArray(behavior?.enumValues) ? behavior.enumValues : [];
    if (!values.length) return null;

    const currentValue = currentSession?.valueOverrideEnabled === true
      ? currentSession?.valueOverride
      : behavior?.defaultValue;
    const nextValue = getNextEnumValue(values, currentValue, behavior?.wrapEnum === true);

    const patch = {
      valueOverrideEnabled: true,
      valueOverride: nextValue,
    };
    updatePanelPreviewSession(controlId, patch);
    return patch;
  }

  const wasChecked = currentPreviewBoolValue(control, currentSession);
  if (wasChecked && behavior?.allowUncheck === false) return {};
  // A bool control remains the familiar off/on toggle unless the author explicitly enables the
  // third state. With it enabled, activation cycles off -> on -> mixed -> off. Keep `checked`
  // false while mixed: ARIA exposes the third value separately and boolean device bindings must
  // never receive an invented third numeric value.
  const allowMixed = behavior?.allowMixed === true && valueType === 'bool';
  const patch = allowMixed && currentSession?.mixed === true
    ? { checked: false, mixed: false, valueOverrideEnabled: false }
    : allowMixed && wasChecked
      ? { checked: false, mixed: true, valueOverrideEnabled: false }
      : { checked: !wasChecked, mixed: false, valueOverrideEnabled: false };
  updatePanelPreviewSession(controlId, patch);
  return patch;
}

export const selectedInteractionPreview = derived(
  [selectedControl, interactionPreviewSessions],
  ([$selectedControl, $sessions]) => {
    const controlId = $selectedControl?._children?.Core?.id;
    if (!controlId) return null;
    return {
      controlId,
      session: {
        ...DEFAULT_SESSION,
        ...($sessions[controlId] ?? {}),
      },
    };
  }
);

export const previewInspection = derived(
  [panels, resolvedActivePanelId, panelPreviewSessions, previewInspectedControlId, selectedComponentId],
  ([$panels, $resolvedActivePanelId, $sessions, $previewInspectedControlId, $selectedComponentId]) => {
    const panel = $panels.find((entry) => entry.id === $resolvedActivePanelId) ?? null;
    if (!panel) return null;

    const availableControls = Array.isArray(panel.controls) ? panel.controls : [];
    const availableIds = new Set(availableControls.map((control) => getControlId(control)).filter(Boolean));
    const fallbackId = availableIds.has($previewInspectedControlId)
      ? $previewInspectedControlId
      : (availableIds.has($selectedComponentId) ? $selectedComponentId : (availableControls[0]?._children?.Core?.id ?? ''));
    const control = availableControls.find((entry) => getControlId(entry) === fallbackId) ?? null;

    if (!control) {
      return {
        panel,
        controlId: '',
        control: null,
        session: null,
        runtime: null,
        resolvedControl: null,
        hasInteractiveModel: false,
      };
    }

    const session = {
      ...createInteractionPreviewSession(control),
      ...($sessions?.[fallbackId] ?? {}),
    };
    const previewOverrides = session?.enabled === false ? {} : session;
    const resolved = resolveInteractiveControl(control, previewOverrides);
    const behavior = control?._children?.Behavior ?? null;
    const hasInteractiveModel = !!behavior
      || Object.keys(control?._children?.Parts?._children ?? {}).length > 0
      || Object.keys(control?._children?.Bindings?._children ?? {}).length > 0
      || Object.keys(control?._children?.States?._children ?? {}).length > 0
      || Object.keys(control?._children?.Animations?._children ?? {}).length > 0;

    return {
      panel,
      controlId: fallbackId,
      control,
      session,
      runtime: serializeInteractionRuntime(resolved.runtime),
      resolvedControl: resolved.control ?? null,
      hasInteractiveModel,
    };
  }
);

export function dumpSelectedInteractionDebug(payload) {
  const selected = get(selectedInteractionPreview);
  if (!selected?.controlId) return;
  setDebugDock({
    title: 'Interaction Debug',
    source: selected.controlId,
    text: JSON.stringify(payload ?? {}, null, 2),
  });
}

export function dumpPreviewInspectionDebug() {
  const inspection = get(previewInspection);
  if (!inspection?.controlId) return;

  setDebugDock({
    title: 'Preview Debug',
    source: inspection.controlId,
    text: JSON.stringify({
      controlId: inspection.controlId,
      type: inspection.control?._children?.Core?.controlType ?? '',
      previewSession: inspection.session,
      runtime: inspection.runtime,
      resolvedControl: inspection.resolvedControl ?? null,
    }, null, 2),
  });
}
