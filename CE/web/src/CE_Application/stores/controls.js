import { derived, get } from 'svelte/store';
import { panels, resolvedActivePanelId, selectedComponentId, selectedComponentIds, selectComponent, clearSelection, keyObjectId, activeEditorTab } from './panels.js';
import { createControl as createControlFromType, getSection, hasSection } from '../models/componentTypes.js';
import { SECTION_DEFAULTS } from '../models/sectionDefaults.js';
import { sanitizeControlName } from '../utils/controlNames.js';
import { insertOffset, duplicateOffset } from './runtimePreferences.js';
import { viewportPanelCenter } from './editorView.js';
import { recordInsertUse } from './insertRecents.js';
import { stateEditScope } from './stateEditScope.js';
import { deepClone } from '../utils/deepClone.js';
import {
  collectControlNames,
  collectSubtreeIds,
  controlPanelRect,
  findControlById,
  findParentOfControl,
  flatControls,
  insertControlIntoTree,
  isContainerControl,
  panelToLocalPoint,
  remintControlIds,
  removeControlFromTree,
  selectionRoots,
  uniqueCopyName,
} from '../utils/containment.js';
import { dropEditablePropertiesWithMissingTargets, dropVariantSettingWithoutVariants, instantiateCustomComponentPackageControl } from '../utils/customComponentPackage.js';
import { isExclusiveSelectBehavior, normalizeExclusiveSelectDefaults } from '../utils/selectGroupUtils.js';
import { deleteNestedValue, setNestedValue, valueAtPath } from './controlTreeUtils.js';
import { mutatePanelControlsByIdsInList, mutatePanelControlsInList, patchPanelControlsInList, updatePanelInList } from './panelDocumentHelpers.js';
import { activeComponentControl, mutateComponentDocumentControl } from './componentWorkspace.js';
import { targetLayerName } from './panelLayerActions.js';
import { resolveControlForSet, withSetPins } from '../models/controlSetFamilies.js';
import { controlSetForPanel } from '../models/controlSets.js';
import { controlSetLibrary } from './controlSetLibraryStore.js';
import { METER_DEVICE_TYPES, meterDeviceDrawn } from '../models/meterDeviceParts.js';
import { meterPictureSize } from '../utils/meterBoxLayout.js';
import { convertRangeControl } from '../utils/rangeControlConversion.js';
import { isDesignerViewPatch } from '../utils/designerViewState.js';
import { followMoves, remapAttachments, withAttached } from '../utils/attachedLabels.js';
import { makeAttachedLabel } from '../utils/attachedLabelFactory.js';
import { LABEL_SHOWS } from '../utils/labelShows.js';

// Re-export for convenience
export { getSection, hasSection };
export { applyPatchObject } from './controlTreeUtils.js';

/**
 * `after` (a panel list one write made from `before`) with each control attached to one that moved
 * moved as far (utils/attachedLabels.js). Every write that can move a control goes through this, so
 * a knob's Labels follow a drag, the arrow keys, the inspector's X and Y, Align and a script alike.
 */
function withAttachedFollowing(before, after, panelId) {
  if (before === after) return after;
  const was = before.find((panel) => panel.id === panelId)?.controls;
  const now = after.find((panel) => panel.id === panelId)?.controls;
  if (!was || !now || was === now) return after;
  const patches = followMoves(was, now);
  if (!patches.size) return after;
  return patchPanelControlsInList(after, panelId, (control) => patches.get(control?._children?.Core?.id) ?? null);
}

/**
 * A custom component open on its own: File › New Custom Component, opened from the library, or
 * imported from a file. It is a document of the component workspace (stores/componentWorkspace.js),
 * not a control on a panel, so the panel selection never named it, and with its tab in front the
 * properties panel said "No panel open": no Interact, React, Assets, Publish or Test Bench, and no
 * way to save it. With its tab in front it is the selection, and the writes below go to it.
 */
export const standaloneComponentControl = derived(
  [activeEditorTab, activeComponentControl],
  ([$tab, $control]) => ($tab?.type === 'component' ? $control ?? null : null),
);

/** The standalone component's id while its tab is in front and no panel is; otherwise null. */
function standaloneComponentId() {
  if (get(resolvedActivePanelId) != null) return null;
  return get(standaloneComponentControl)?._children?.Core?.id ?? null;
}

/**
 * The currently selected control object (derived).
 * null when no component is selected (panel mode).
 */
export const selectedControl = derived(
  [panels, resolvedActivePanelId, selectedComponentId, selectedComponentIds, keyObjectId, standaloneComponentControl],
  ([$panels, $resolvedActivePanelId, $selectedComponentId, $ids, $keyId, $standalone]) => {
    if ($standalone) return $standalone;
    // In multi-select, show the key object (orange); in single-select, show the one selected
    const targetId = $ids.size > 1 && $keyId ? $keyId : $selectedComponentId;
    if (targetId == null) return null;
    const panel = $panels.find(p => p.id === $resolvedActivePanelId);
    if (!panel) return null;
    return findControlById(panel.controls, targetId);
  }
);

/**
 * All currently selected control objects (derived).
 */
export const selectedControls = derived(
  [panels, resolvedActivePanelId, selectedComponentIds, standaloneComponentControl],
  ([$panels, $resolvedActivePanelId, $ids, $standalone]) => {
    if ($standalone) return [$standalone];
    if ($ids.size === 0) return [];
    const panel = $panels.find(p => p.id === $resolvedActivePanelId);
    if (!panel) return [];
    return flatControls(panel.controls).filter(c => $ids.has(c._children?.Core?.id));
  }
);

const STATE_SCOPABLE_PREFIXES = [
  'Background.', 'Text.', 'Icon.', 'Effects.', 'ContentLayout.',
  // Screen lighting is edited from the same state-aware Effects tab. Keeping these roots out of
  // the scope made a state-labelled edit silently overwrite the base Display/Pixel document.
  'Display.', 'Pixel.',
];
const STATE_SCOPABLE_EXACT = new Set(['Transform.scale', 'Transform.rotation', 'Transform.opacity']);

function isStateScopablePath(path) {
  if (!path) return false;
  if (STATE_SCOPABLE_EXACT.has(path)) return true;
  return STATE_SCOPABLE_PREFIXES.some((prefix) => path.startsWith(prefix));
}

export function inspectorStateNameForPath(path) {
  const scope = get(stateEditScope);
  if (scope?.mode !== 'state' || !scope?.stateName) return '';
  return isStateScopablePath(path) ? scope.stateName : '';
}

function deepEqual(left, right) {
  return JSON.stringify(left) === JSON.stringify(right);
}

function ensureStatePatchMap(control, stateName) {
  const states = control?._children?.States;
  const state = states?._children?.[stateName];
  if (!state) return null;
  if (!state.patches || typeof state.patches !== 'object') state.patches = {};
  if (!state.patches.component || typeof state.patches.component !== 'object') {
    state.patches.component = {};
  }
  return state.patches.component;
}

function applyStateScopedValue(control, stateName, path, value) {
  const patchMap = ensureStatePatchMap(control, stateName);
  if (!patchMap) return false;

  // A whole-node replacement supersedes every older leaf override below it.
  // Leaving both entries in this flat map lets the older child apply after
  // the new parent (for example Display.fields followed by a stale
  // Display.fields.0.colour), so the UI immediately resurrects old data.
  const descendantPrefix = `${path}.`;
  for (const existingPath of Object.keys(patchMap)) {
    if (existingPath.startsWith(descendantPrefix)) delete patchMap[existingPath];
  }

  const baseValue = valueAtPath(control, path);
  if (deepEqual(baseValue, value)) {
    delete patchMap[path];
  } else {
    patchMap[path] = deepClone(value);
  }
  return true;
}

export function applyResolvedValue(control, path, value) {
  setNestedValue(control, path, value);
  return true;
}

/**
 * Apply a property edit made by a state-aware inspector. Generic document
 * writers deliberately do not consult the global inspector scope: scripts,
 * previews and canvas commands must keep writing the base document. A
 * pinned inspector only writes to controls that have the selected state.
 * Writing their base values while the UI says "Editing Hover" changes the
 * normal appearance without warning.
 */
export function applyInspectorResolvedValue(control, path, value, stateName = inspectorStateNameForPath(path)) {
  if (stateName) return applyStateScopedValue(control, stateName, path, value);
  // Enforce each target's own size limits for both inspector and toolbar edits,
  // including multi-selection. A zero maximum means unbounded. If imported
  // limits conflict, the minimum wins rather than permitting a negative range.
  if (path === 'Transform.width' || path === 'Transform.height') {
    const axis = path === 'Transform.width' ? 'Width' : 'Height';
    const transform = getSection(control, 'Transform');
    const numeric = Number(value);
    if (!Number.isFinite(numeric)) return false;
    const bounds = (name) => {
      const min = Math.max(1, Number(transform?.[`min${name}`]) || 0);
      const max = Number(transform?.[`max${name}`]);
      return [min, max > 0 ? Math.max(min, max) : Infinity];
    };
    const [minimum, maximum] = bounds(axis);
    value = Math.max(minimum, Math.min(maximum, numeric));
    const otherAxis = axis === 'Width' ? 'Height' : 'Width';
    const current = Number(transform?.[axis.toLowerCase()]);
    const other = Number(transform?.[otherAxis.toLowerCase()]);
    if (transform?.aspectLock && current > 0 && other > 0 && Number.isFinite(current) && Number.isFinite(other)) {
      const ratio = other / current;
      const [otherMin, otherMax] = bounds(otherAxis);
      const low = Math.max(minimum, otherMin / ratio);
      const high = Math.min(maximum, otherMax / ratio);
      // No legal ratio-preserving size: reject the edit instead of violating a limit.
      if (low > high) return false;
      value = Math.max(low, Math.min(high, numeric));
      const pairedPath = `Transform.${otherAxis.toLowerCase()}`;
      applyResolvedValue(control, pairedPath, value * ratio);
      pinDraftForSets(control, { [pairedPath]: value * ratio });
    }
  }
  const changed = applyResolvedValue(control, path, value);
  pinDraftForSets(control, { [path]: value });
  return changed;
}

// An author's edit is pinned against the control set where the rule could not otherwise see it
// (models/controlSetFamilies.js, PINS): every inspector write goes through here or through
// `pinForSets` below. A state-scoped edit is the state's, and presets, resets and gestures write
// through applyControlPatch, which does not pin.
function pinDraftForSets(draft, patch) {
  const pinned = withSetPins(draft, patch);
  if (pinned !== patch) applyResolvedValue(draft, 'Core.setOverrides', pinned['Core.setOverrides']);
}

const pinForSets = (control, patch) => (patch ? withSetPins(control, patch) : patch);

function isBehaviorPath(path) {
  return String(path ?? '').startsWith('Behavior.');
}

function shouldNormalizeExclusiveSelection(paths = []) {
  return Array.from(paths).some((path) => isBehaviorPath(path));
}

function normalizeExclusiveSelectionInList(list, panelId, preferredControlIds = []) {
  return updatePanelInList(list, panelId, (panel) => {
    const nextControls = normalizeExclusiveSelectDefaults(panel?.controls ?? [], preferredControlIds);
    if (nextControls === panel?.controls) return panel;
    return { ...panel, controls: nextControls, modified: true };
  });
}

/**
 * Update a property on ALL selected controls at once.
 * Single panels.update call for efficiency.
 */
export function updateSelectedProperty(path, value) {
  const panelId = get(resolvedActivePanelId);
  const standaloneId = standaloneComponentId();
  if (standaloneId) {
    mutateComponentDocumentControl(standaloneId, (draft) => {
      applyResolvedValue(draft, path, value);
      pinDraftForSets(draft, { [path]: value });
      return true;
    });
    return;
  }
  const ids = get(selectedComponentIds);
  if (panelId == null || ids.size === 0) return;

  const preferredControlIds = isBehaviorPath(path) ? [...ids] : [];

  panels.update((list) => {
    // Copies only what the write passes through; see patchPanelControlsInList.
    let nextList = patchPanelControlsInList(list, panelId,
      (control) => (ids.has(control?._children?.Core?.id) ? pinForSets(control, { [path]: value }) : null));

    if (isBehaviorPath(path)) {
      nextList = normalizeExclusiveSelectionInList(nextList, panelId, preferredControlIds);
    }

    return withAttachedFollowing(list, nextList, panelId);
  });
}

export function updateSelectedInspectorProperty(path, value, stateName = inspectorStateNameForPath(path)) {
  const panelId = get(resolvedActivePanelId);
  const standaloneId = standaloneComponentId();
  if (standaloneId) {
    mutateComponentDocumentControl(standaloneId, (draft) => applyInspectorResolvedValue(draft, path, value, stateName));
    return;
  }
  const ids = get(selectedComponentIds);
  if (panelId == null || ids.size === 0) return;

  panels.update((list) => withAttachedFollowing(list, mutatePanelControlsByIdsInList(list, panelId, ids, (draft) => {
    return applyInspectorResolvedValue(draft, path, value, stateName);
  }), panelId));
}

/** Apply distinct inspector patches to selected controls in one document update. */
export function applyInspectorControlPatchesById(patchesByControlId) {
  const panelId = get(resolvedActivePanelId);
  const standaloneId = standaloneComponentId();
  if (standaloneId && patchesByControlId?.has(standaloneId)) {
    mutateComponentDocumentControl(standaloneId, (draft) => {
      let changed = false;
      for (const [path, value] of Object.entries(patchesByControlId.get(standaloneId) ?? {})) {
        changed = applyInspectorResolvedValue(draft, path, value) || changed;
      }
      return changed;
    });
    return;
  }
  if (panelId == null || !patchesByControlId?.size) return;
  const selectedIds = get(selectedComponentIds);
  panels.update((list) => withAttachedFollowing(list, mutatePanelControlsInList(
    list,
    panelId,
    (control) => {
      const id = control?._children?.Core?.id;
      return selectedIds.has(id) && patchesByControlId.has(id);
    },
    (draft) => {
      const patch = patchesByControlId.get(draft?._children?.Core?.id);
      let changed = false;
      for (const [path, value] of Object.entries(patch ?? {})) {
        changed = applyInspectorResolvedValue(draft, path, value) || changed;
      }
      return changed;
    },
  ), panelId));
}

/**
 * Where a new control of size w×h should land: centred on the visible part
 * of the canvas (falling back to the panel centre), clamped inside the panel,
 * stepped off anything already sitting at that exact spot so repeated inserts
 * don't stack invisibly. The old behaviour — a blind +offset cascade from the
 * origin — walked new controls straight off the panel around the 20th insert.
 */
function resolveInsertPosition(panel, w, h) {
  const panelW = panel.width ?? 600;
  const panelH = panel.height ?? 400;
  const center = get(viewportPanelCenter);
  const clampX = (v) => Math.max(0, Math.min(v, Math.max(0, panelW - w)));
  const clampY = (v) => Math.max(0, Math.min(v, Math.max(0, panelH - h)));
  let x = clampX(Math.round((center?.x ?? panelW / 2) - w / 2));
  let y = clampY(Math.round((center?.y ?? panelH / 2) - h / 2));

  const occupiedAt = (px, py) => panel.controls.some((c) => {
    const t = c._children?.Transform;
    return t && Math.abs(t.x - px) < 2 && Math.abs(t.y - py) < 2;
  });
  const step = Math.max(4, get(insertOffset) || 16);
  for (let i = 0; i < 20 && occupiedAt(x, y); i++) {
    const nx = clampX(x + step);
    const ny = clampY(y + step);
    if (nx === x && ny === y) break;
    x = nx;
    y = ny;
  }
  return { x, y };
}

/** The size a new meter drawn as a picture by the panel's set is inserted at, or null. */
function pictureInsertSize(control, panel) {
  if (!METER_DEVICE_TYPES.has(String(control?._children?.Core?.controlType ?? ''))) return null;
  const library = get(controlSetLibrary);
  const drawn = resolveControlForSet(control, controlSetForPanel(panel, library), { document: panel.controlSets ?? [], library });
  return meterDeviceDrawn(drawn) ? meterPictureSize(drawn?._children?.Parts?._children ?? {}) : null;
}

/** Exactly one selected container → new controls insert into it. */
function selectedContainerParentId(panel) {
  const sel = get(selectedComponentIds);
  if (sel.size !== 1) return null;
  const selId = [...sel][0];
  const selected = findControlById(panel.controls, selId);
  return selected && isContainerControl(selected) ? selId : null;
}

/**
 * Add a new control to the active panel — centred in the current view (or on
 * an explicit drop point), and into the selected container when there is one.
 * @param {string} type - Component type (e.g., 'Background', 'Label', 'Button')
 * @param {object} overrides - Optional per-section property overrides
 * @param {object} options - { at: {x, y} } — panel-space point to centre the
 *   new control on (drag-and-drop from the Insert panel); skips the stagger
 *   and the selected-container targeting, the drop point is the intent.
 * @returns {object|null} The created control, or null if no panel is active
 */
export function addControl(type, overrides = {}, { at = null } = {}) {
  const panelId = get(resolvedActivePanelId);
  if (panelId == null) return null;

  const panel = get(panels).find(p => p.id === panelId);
  // Land on the layer the dock is pointing at. Without this every control lands on Main and working
  // on any other layer means drawing, selecting, and re-assigning by hand — one at a time. An
  // explicit Core.layer in `overrides` still wins: a caller that named a layer meant it.
  // (The old length-based insert stagger is gone — resolveInsertPosition below places controls.)
  if (overrides.Core?.layer == null) {
    overrides = { ...overrides, Core: { ...(overrides.Core ?? {}), layer: targetLayerName() } };
  }

  const control = createControlFromType(type, overrides);
  const id = control._children.Core.id;
  // A new Custom Component does not start with a published property for a layer it does not have
  // (customComponentPackage.js). Here and not in createControl: that is also the pristine a saved
  // control is a difference from, and changing it would change what older files read back as.
  if (type === 'CustomComponent') { dropEditablePropertiesWithMissingTargets(control); dropVariantSettingWithoutVariants(control); }

  let parentId = null;
  if (panel && !overrides.Transform && control._children.Transform) {
    const t = control._children.Transform;
    // A meter its set draws as a picture (a needle dial, a counter) lands in a box of the picture's
    // shape, so it fills it; a bar meter lays itself out in the bar's usual box (utils/meterBoxLayout.js).
    const picture = pictureInsertSize(control, panel);
    if (picture) {
      t.width = picture.width;
      t.height = picture.height;
    }
    const w = t.width ?? 100;
    const h = t.height ?? 40;

    if (at) {
      const panelW = panel.width ?? 600;
      const panelH = panel.height ?? 400;
      t.x = Math.max(0, Math.min(Math.round(at.x - w / 2), Math.max(0, panelW - w)));
      t.y = Math.max(0, Math.min(Math.round(at.y - h / 2), Math.max(0, panelH - h)));
    } else {
      const pos = resolveInsertPosition(panel, w, h);

      parentId = selectedContainerParentId(panel);
      if (parentId) {
        const parent = findControlById(panel.controls, parentId);
        const parentW = parent?._children?.Transform?.width ?? w;
        const parentH = parent?._children?.Transform?.height ?? h;
        const local = panelToLocalPoint(panel.controls, parentId, pos.x, pos.y);
        t.x = Math.max(0, Math.min(Math.round(local.x), Math.max(0, parentW - w)));
        t.y = Math.max(0, Math.min(Math.round(local.y), Math.max(0, parentH - h)));
      } else {
        t.x = pos.x;
        t.y = pos.y;
      }
    }
  }
  recordInsertUse(type);

  panels.update(list =>
    list.map(p => {
      if (p.id !== panelId) return p;
      const controls = parentId
        ? insertControlIntoTree(p.controls, parentId, control)
        : [...p.controls, control];
      return { ...p, controls, modified: true };
    })
  );

  // Auto-select the new control
  selectComponent(id);
  return control;
}

/**
 * A Label attached to a control, showing `shows` of it (utils/labelShows.js): placed beside it
 * (attachedLabelRect), lettered as the control's own text was, bare (no fill, no border), named after
 * the control, and put in the same container. The selection stays on the control, so its Labels tab
 * can add the next. Returns the Label, or null.
 */
export function addAttachedLabel(ownerId, shows, { content = null } = {}) {
  const panelId = get(resolvedActivePanelId);
  const panel = panelId == null ? null : get(panels).find((p) => p.id === panelId);
  const owner = panel ? findControlById(panel.controls, ownerId) : null;
  // A caption in its own words (`shows` '' and `content`), or what it shows of the control.
  const ownWords = !shows && content !== null;
  const menuWords = ownWords ? 'Caption' : LABEL_SHOWS.find(([key]) => key && key === shows)?.[1];
  if (!owner || !menuWords) return null;
  const ownerCore = owner._children.Core;
  const name = uniqueControlName(collectControlNames(panel.controls),
    `${ownerCore.name || ownerCore.controlType || 'Control'} ${menuWords.replace(/ of$/, '')}`, 'Label');
  const label = makeAttachedLabel(owner, ownWords ? '' : shows, { content: ownWords ? String(content) : '', core: { name, layer: ownerCore.layer ?? targetLayerName() } });
  const parentId = findParentOfControl(panel.controls, ownerId)?._children?.Core?.id ?? null;
  panels.update((list) => list.map((p) => (p.id !== panelId ? p : {
    ...p,
    controls: insertControlIntoTree(p.controls, parentId, label),
    modified: true,
  })));
  return label;
}

export function addCustomComponentPackage(value, overrides = {}) {
  const panelId = get(resolvedActivePanelId);
  if (panelId == null) return null;

  const panel = get(panels).find(p => p.id === panelId);
  const nextId = `ctrl_${Date.now()}_${Math.random().toString(36).slice(2, 6)}`;
  let transformOverrides = overrides.Transform ?? overrides.transform ?? null;
  if (panel && !transformOverrides) {
    // The package's own size isn't known until instantiation — assume a
    // typical footprint for centring; the clamp keeps it on the panel.
    transformOverrides = resolveInsertPosition(panel, 120, 120);
  }

  const control = instantiateCustomComponentPackageControl(value, {
    ...overrides,
    id: nextId,
    Transform: transformOverrides,
  });
  if (!control?._children?.Core?.id) return null;
  const id = control._children.Core.id;
  // Same rule as addControl: a component dropped from the library lands on the layer being worked
  // on, not always on Main. The instantiated control always carries Core.layer (it is a section
  // default), so the test is on what the CALLER asked for, not on what came out.
  if (overrides.Core?.layer == null) control._children.Core.layer = targetLayerName();

  panels.update(list =>
    list.map(p => {
      if (p.id !== panelId) return p;
      return { ...p, controls: [...p.controls, control], modified: true };
    })
  );

  selectComponent(id);
  return control;
}

/**
 * Remove a control from the active panel by its Core.id.
 */
export function removeControl(id) {
  const panelId = get(resolvedActivePanelId);
  if (panelId == null) return;

  let removedIds = [id];

  panels.update(list =>
    list.map(p => {
      if (p.id !== panelId) return p;
      if (!findControlById(p.controls, id)) return p;
      // The Labels attached to it, or to anything inside it, go with it (utils/attachedLabels.js).
      let controls = p.controls;
      removedIds = [];
      for (const target of withAttached(p.controls, [id])) {
        const { controls: without, removed } = removeControlFromTree(controls, target);
        if (!removed) continue;
        controls = without;
        removedIds.push(...collectSubtreeIds(removed));
      }
      return { ...p, controls, modified: true };
    })
  );

  // Remove the whole deleted subtree from the selection
  selectedComponentIds.update(ids => {
    if (!removedIds.some(removedId => ids.has(removedId))) return ids;
    const next = new Set(ids);
    for (const removedId of removedIds) next.delete(removedId);
    return next;
  });

  // Clear key object if it was inside the deleted subtree
  if (removedIds.includes(get(keyObjectId))) {
    keyObjectId.set(null);
  }
}

/**
 * Duplicate a control in the active panel.
 * @param {string} id - Core.id of the control to duplicate
 * @returns {object|null} The duplicated control, or null
 */
/**
 * Duplicate one or more controls in the active panel.
 * Accepts a single id or an array/Set of ids.
 * @param {string|string[]|Set<string>} ids - Core.id(s) of the control(s) to duplicate
 * @returns {object[]|null} The duplicated controls, or null
 */
export function duplicateControl(ids) {
  const panelId = get(resolvedActivePanelId);
  if (panelId == null) return null;

  // Normalise to array
  const idList = typeof ids === 'string' ? [ids] : [...ids];

  const panel = get(panels).find(p => p.id === panelId);
  if (!panel) return null;

  // When a container and its descendant are both selected, duplicate only the
  // container — the descendant rides along in the subtree copy. The Labels attached to what is
  // copied are copied too, and attached to the copies (utils/attachedLabels.js).
  const rootIds = selectionRoots(panel.controls, withAttached(panel.controls, idList));

  const existingNames = collectControlNames(panel.controls);
  const clones = [];
  const idMap = new Map();
  for (const id of rootIds) {
    const source = findControlById(panel.controls, id);
    if (!source) continue;

    // Fresh ids for the control and every descendant; a unique name for the
    // root (names are script handles — same rule as paste).
    const clone = remintControlIds(source, idMap);
    clone._children.Core.name = uniqueCopyName(existingNames, clone._children.Core.name);
    existingNames.add(clone._children.Core.name);

    if (clone._children.Transform) {
      const offset = get(duplicateOffset);
      clone._children.Transform.x += offset;
      clone._children.Transform.y += offset;
    }

    if (isExclusiveSelectBehavior(clone?._children?.Behavior) && clone._children.Behavior.defaultValue === true) {
      clone._children.Behavior.defaultValue = false;
    }

    const parent = findParentOfControl(panel.controls, id);
    clones.push({ clone, parentId: parent?._children?.Core?.id ?? null });
  }

  if (clones.length === 0) return null;
  for (const { clone } of clones) remapAttachments(clone, idMap);

  panels.update(list =>
    list.map(p => {
      if (p.id !== panelId) return p;
      let controls = p.controls;
      for (const { clone, parentId } of clones) {
        controls = insertControlIntoTree(controls, parentId, clone);
      }
      return { ...p, controls, modified: true };
    })
  );

  // Select all duplicated controls
  const newIds = new Set(clones.map(({ clone }) => clone._children.Core.id));
  selectedComponentIds.set(newIds);

  return clones.map(({ clone }) => clone);
}

/**
 * Duplicate controls at their exact positions, leaving the selection alone.
 * Backs the Alt+drag gesture: the dragged originals move on, and these clones
 * stay behind where the gesture started.
 * @param {string|string[]|Set<string>} ids
 * @returns {object[]|null} The clones, or null
 */
export function duplicateControlsInPlace(ids) {
  const panelId = get(resolvedActivePanelId);
  if (panelId == null) return null;

  const idList = typeof ids === 'string' ? [ids] : [...ids];
  const panel = get(panels).find(p => p.id === panelId);
  if (!panel) return null;

  const rootIds = selectionRoots(panel.controls, withAttached(panel.controls, idList));
  const existingNames = collectControlNames(panel.controls);
  const clones = [];
  const idMap = new Map();
  for (const id of rootIds) {
    const source = findControlById(panel.controls, id);
    if (!source) continue;
    const clone = remintControlIds(source, idMap);
    clone._children.Core.name = uniqueCopyName(existingNames, clone._children.Core.name);
    existingNames.add(clone._children.Core.name);
    if (isExclusiveSelectBehavior(clone?._children?.Behavior) && clone._children.Behavior.defaultValue === true) {
      clone._children.Behavior.defaultValue = false;
    }
    const parent = findParentOfControl(panel.controls, id);
    clones.push({ clone, parentId: parent?._children?.Core?.id ?? null });
  }
  if (clones.length === 0) return null;
  for (const { clone } of clones) remapAttachments(clone, idMap);

  panels.update(list =>
    list.map(p => {
      if (p.id !== panelId) return p;
      let controls = p.controls;
      for (const { clone, parentId } of clones) {
        controls = insertControlIntoTree(controls, parentId, clone);
      }
      return { ...p, controls, modified: true };
    })
  );

  return clones.map(({ clone }) => clone);
}

/**
 * The name a control can actually be given: not blank, and not one another control already has.
 *
 * `Core.name` is the SCRIPT-ADDRESSABLE handle — `set("cutoff.value", 0.7)` finds a control by
 * this string — so two controls sharing one is not a cosmetic clash, it is an ambiguous script
 * target. Add, duplicate and paste have gone through a uniquifier since the paste/duplicate
 * unification (`uniqueCopyName`, utils/containment.js); rename was the hole, writing whatever was
 * typed straight into the document.
 *
 * The suffix rule here is deliberately NOT `uniqueCopyName`'s `_copy`: someone renaming `knob3` to
 * `cutoff` when `cutoff` exists means "another cutoff", so they get `cutoff_2`, not `cutoff_copy`.
 *
 * @param {Set<string>} existingNames - names already in use (the control's own name excluded)
 * @param {string} desired
 * @param {string} fallback - used when `desired` is blank; the control's type, normally
 */
export function uniqueControlName(existingNames, desired, fallback = 'control') {
  // No dots: a name is the first segment of a script path, and a dot would end it early. See
  // utils/controlNames.js.
  const base = sanitizeControlName(String(desired ?? '').trim() || String(fallback ?? '').trim() || 'control');
  if (!existingNames.has(base)) return base;
  let n = 2;
  while (existingNames.has(`${base}_${n}`)) n++;
  return `${base}_${n}`;
}

/**
 * Rename a control, honestly.
 *
 * The tree's inline rename used to do `if (renameValue.trim()) updateControlProperty(...)`, which
 * meant clearing the field discarded the edit without a word, and typing a name another control
 * already had applied it anyway. Both are decided here instead of at each call site, because
 * there are three call sites (tree row, tree context menu, the Core card's Name field) and they
 * were not going to agree on their own:
 *
 *   - a blank falls back to the control's type name, so the row always says *something*
 *   - a name in use gets `_2`, `_3`… (see uniqueControlName)
 *
 * The applied name comes back so the caller can say what happened when it is not what was typed —
 * a silent correction is only marginally better than a silent discard.
 *
 * @param {string} controlId
 * @param {string} requestedName
 * @returns {{ applied: string, requested: string, changed: boolean } | null}
 */
export function renameControl(controlId, requestedName) {
  if (controlId == null) return null;
  const requested = String(requestedName ?? '').trim();
  const allowed = sanitizeControlName(requested);

  const panelId = get(resolvedActivePanelId);
  const panel = panelId == null ? null : get(panels).find((p) => p.id === panelId);
  const control = panel ? findControlById(panel.controls, controlId) : null;

  // No panel means the component-workspace document, whose control list this store cannot see.
  // Applying the trimmed name unchecked is what happened before and is still the honest thing to
  // do there — better a name than a silently dropped edit.
  if (!panel || !control) {
    if (!allowed) return null;
    updateControlProperty(controlId, 'Core.name', allowed);
    return { applied: allowed, requested, changed: true };
  }

  const core = control._children?.Core ?? {};
  const currentName = String(core.name ?? '');
  const existingNames = collectControlNames(panel.controls);
  existingNames.delete(currentName);

  const applied = uniqueControlName(existingNames, requested, core.controlType ?? 'control');
  if (applied !== currentName) updateControlProperty(controlId, 'Core.name', applied);
  return { applied, requested, changed: applied !== currentName };
}

/**
 * Update a property on a control using a dot-notation path.
 * Path is relative to the control's _children, e.g.:
 *   "Transform.x" → control._children.Transform.x
 *   "Background.Fill.colour" → control._children.Background._children.Fill.colour
 *
 * @param {string} controlId - Core.id of the control
 * @param {string} path - Dot-notation path (e.g., "Transform.x", "Background.Fill.colour")
 * @param {*} value - The new value
 */
export function updateControlProperty(controlId, path, value) {
  applyControlPatchesById(new Map([[controlId, { [path]: value }]]), undefined, { pin: true });
}

export function updateInspectorControlProperty(
  controlId,
  path,
  value,
  stateName = inspectorStateNameForPath(path),
) {
  const panelId = get(resolvedActivePanelId);
  if (panelId == null) {
    mutateComponentDocumentControl(controlId, (draft) => {
      return applyInspectorResolvedValue(draft, path, value, stateName);
    });
    return;
  }

  panels.update((list) => withAttachedFollowing(list, mutatePanelControlsInList(
    list,
    panelId,
    (control) => control?._children?.Core?.id === controlId,
    (draft) => {
      return applyInspectorResolvedValue(draft, path, value, stateName);
    },
  ), panelId));
}

export function applyControlPatchesById(patchesByControlId, targetPanelId = get(resolvedActivePanelId), { pin = false } = {}) {
  const panelId = targetPanelId;
  if (!patchesByControlId || patchesByControlId.size === 0) return;
  // What the Component Designer is showing (utils/designerViewState.js) is kept on the control but
  // is not an edit: a write of that and nothing else leaves the document's modified flag alone.
  const viewOnly = [...patchesByControlId.values()].every(isDesignerViewPatch);

  if (panelId == null) {
    for (const [controlId, patch] of patchesByControlId.entries()) {
      mutateComponentDocumentControl(controlId, (draft) => {
        if (!patch || Object.keys(patch).length === 0) return false;
        for (const [path, value] of Object.entries(patch)) {
          applyResolvedValue(draft, path, value);
        }
        if (pin && !viewOnly) pinDraftForSets(draft, patch);
        return true;
      }, { view: viewOnly });
    }
    return;
  }

  const preferredControlIds = [...patchesByControlId.keys()];
  const shouldNormalize = shouldNormalizeExclusiveSelection(
    preferredControlIds.flatMap((controlId) => Object.keys(patchesByControlId.get(controlId) ?? {}))
  );

  panels.update((list) => {
    const wasModified = list.find((panel) => panel.id === panelId)?.modified;
    // Drag, group resize, nudge and align all land here. Copying only what each path passes
    // through, instead of deepCloning every control touched, is what keeps a select-all nudge from
    // copying (and undo history from keeping) the whole panel.
    let nextList = patchPanelControlsInList(list, panelId, (control) => {
      const patch = patchesByControlId.get(control?._children?.Core?.id) ?? null;
      return pin && !viewOnly ? pinForSets(control, patch) : patch;
    });

    if (shouldNormalize) {
      nextList = normalizeExclusiveSelectionInList(nextList, panelId, preferredControlIds);
    }
    if (viewOnly) {
      nextList = updatePanelInList(nextList, panelId, (panel) => (
        panel.modified === wasModified ? panel : { ...panel, modified: wasModified }
      ));
      return nextList;
    }

    return withAttachedFollowing(list, nextList, panelId);
  });
}

export function applyControlPatch(controlId, patch, { pin = false } = {}) {
  if (!patch || Object.keys(patch).length === 0) return;
  applyControlPatchesById(new Map([[controlId, patch]]), undefined, { pin });
}

/**
 * Swap whole controls in place, by id. For an operation that REBUILDS a control rather than patching
 * paths — a linked custom component updated from its library source can gain and lose sections, and a
 * patch can only set values. One store update, so one undo step however many controls it replaces.
 */
/**
 * Change a Knob into a Slider or a Slider into a Knob (utils/rangeControlConversion.js): one store
 * write, so one undo step. Returns the control as it now is, or null when it is neither.
 */
export function convertRangeControlType(controlId) {
  const panel = get(panels).find((entry) => entry.id === get(resolvedActivePanelId));
  const control = panel ? findControlById(panel.controls, controlId) : null;
  const next = convertRangeControl(control);
  if (!next) return null;
  replaceControlsById(new Map([[controlId, next]]));
  return next;
}

export function replaceControlsById(replacements, targetPanelId = get(resolvedActivePanelId)) {
  if (!replacements || replacements.size === 0) return;
  if (targetPanelId == null) {
    for (const [controlId, next] of replacements.entries()) {
      mutateComponentDocumentControl(controlId, (draft) => {
        for (const key of Object.keys(draft)) delete draft[key];
        Object.assign(draft, deepClone(next));
        return true;
      });
    }
    return;
  }
  panels.update((list) => mutatePanelControlsInList(
    list,
    targetPanelId,
    (control) => replacements.has(control?._children?.Core?.id),
    (draft) => deepClone(replacements.get(draft?._children?.Core?.id)),
  ));
}

export function applyInspectorControlPatch(controlId, patch) {
  if (!patch || Object.keys(patch).length === 0) return;
  const panelId = get(resolvedActivePanelId);

  const applyPatch = (draft) => {
    let changed = false;
    for (const [path, value] of Object.entries(patch)) {
      changed = applyInspectorResolvedValue(draft, path, value) || changed;
    }
    return changed;
  };

  if (panelId == null) {
    mutateComponentDocumentControl(controlId, applyPatch);
    return;
  }

  panels.update((list) => mutatePanelControlsInList(
    list,
    panelId,
    (control) => control?._children?.Core?.id === controlId,
    applyPatch,
  ));
}

export function applySelectedPatch(patch, { pin = false } = {}) {
  const panelId = get(resolvedActivePanelId);
  const ids = get(selectedComponentIds);
  if (panelId == null || ids.size === 0 || !patch || Object.keys(patch).length === 0) return;

  const preferredControlIds = [...ids];
  const shouldNormalize = shouldNormalizeExclusiveSelection(Object.keys(patch));

  panels.update((list) => {
    // A preset applied to a whole selection: copies only what the paths pass through.
    let nextList = patchPanelControlsInList(list, panelId,
      (control) => (ids.has(control?._children?.Core?.id) ? (pin ? pinForSets(control, patch) : patch) : null));

    if (shouldNormalize) {
      nextList = normalizeExclusiveSelectionInList(nextList, panelId, preferredControlIds);
    }

    return withAttachedFollowing(list, nextList, panelId);
  });
}

export function removeControlNode(controlId, path) {
  const panelId = get(resolvedActivePanelId);
  if (!path) return;

  if (panelId == null) {
    mutateComponentDocumentControl(controlId, (draft) => {
      deleteNestedValue(draft, path);
      return true;
    });
    return;
  }

  panels.update((list) =>
    mutatePanelControlsInList(
      list,
      panelId,
      (control) => control?._children?.Core?.id === controlId,
      (draft) => {
        deleteNestedValue(draft, path);
        return true;
      }
    )
  );
}

/**
 * Add a section to a control.
 * @param {string} controlId - Core.id
 * @param {string} sectionName - Section type (e.g., 'Effects', 'Grid')
 */
export function addSection(controlId, sectionName) {
  const defaults = SECTION_DEFAULTS[sectionName];
  if (!defaults) {
    console.warn(`[addSection] No defaults for section "${sectionName}"`);
    return;
  }

  const panelId = get(resolvedActivePanelId);
  if (panelId == null) return;

  panels.update((list) =>
    mutatePanelControlsInList(
      list,
      panelId,
      (control) => control?._children?.Core?.id === controlId,
      (draft, original) => {
        if (original._children[sectionName]) return false;
        draft._children[sectionName] = deepClone(defaults);
        return true;
      }
    )
  );
}

/**
 * Add multiple sections to a control in a single store update.
 * Missing/unknown sections are ignored, existing sections are preserved.
 */
export function addSections(controlId, sectionNames = []) {
  const requested = Array.from(new Set(sectionNames.filter(Boolean)));
  if (!requested.length) return;

  const entries = requested
    .map((sectionName) => [sectionName, SECTION_DEFAULTS[sectionName]])
    .filter(([, defaults]) => !!defaults);

  if (!entries.length) return;

  const unknown = requested.filter((sectionName) => !SECTION_DEFAULTS[sectionName]);
  for (const sectionName of unknown) {
    console.warn(`[addSections] No defaults for section "${sectionName}"`);
  }

  const panelId = get(resolvedActivePanelId);
  if (panelId == null) return;

  panels.update((list) =>
    mutatePanelControlsInList(
      list,
      panelId,
      (control) => control?._children?.Core?.id === controlId,
      (draft, original) => {
        const missingEntries = entries.filter(([sectionName]) => !original._children?.[sectionName]);
        if (!missingEntries.length) return false;

        for (const [sectionName, sectionDefaults] of missingEntries) {
          draft._children[sectionName] = deepClone(sectionDefaults);
        }

        return true;
      }
    )
  );
}

/**
 * Remove a section from a control.
 * Cannot remove Core or Transform.
 */
export function removeSection(controlId, sectionName) {
  if (sectionName === 'Core' || sectionName === 'Transform') {
    console.warn(`[removeSection] Cannot remove mandatory section "${sectionName}"`);
    return;
  }

  const panelId = get(resolvedActivePanelId);
  if (panelId == null) return;

  panels.update((list) =>
    mutatePanelControlsInList(
      list,
      panelId,
      (control) => control?._children?.Core?.id === controlId,
      (draft) => {
        delete draft._children[sectionName];
        return true;
      }
    )
  );
}

/**
 * Move one or more controls into a container (or to the top level when
 * newParentId is null), placing each at panel-local coords {x, y}. Rejects
 * moving a control into its own subtree. One panels.update = one undo step.
 * @param {{id:string, x:number, y:number}[]} entries
 * @param {string|null} newParentId - Container Core.id, or null for top level
 */
export function reparentControls(entries, newParentId) {
  const panelId = get(resolvedActivePanelId);
  if (panelId == null || !entries?.length) return;

  panels.update(list =>
    list.map(p => {
      if (p.id !== panelId) return p;

      let controls = p.controls;
      let changed = false;

      for (const { id, x, y } of entries) {
        if (id == null || id === newParentId) continue;
        // Reject moves into a non-container or into the control's own subtree
        if (newParentId != null) {
          const target = findControlById(controls, newParentId);
          const source = findControlById(controls, id);
          if (!target || !isContainerControl(target) || !source) continue;
          if (collectSubtreeIds(source).includes(newParentId)) continue;
        }

        const { controls: without, removed } = removeControlFromTree(controls, id);
        if (!removed) continue;

        const moved = deepClone(removed);
        if (moved._children.Transform) {
          moved._children.Transform.x = Math.round(x);
          moved._children.Transform.y = Math.round(y);
        }

        controls = insertControlIntoTree(without, newParentId, moved);
        changed = true;
      }

      if (!changed) return p;
      return { ...p, controls, modified: true };
    })
  );
}

/**
 * Wrap the current selection in a new Container sized to its bounding box.
 * Children keep their visual positions (coords converted to container-local).
 */
export function groupSelectionIntoContainer(padding = 12) {
  const panelId = get(resolvedActivePanelId);
  const ids = [...get(selectedComponentIds)];
  if (panelId == null || ids.length === 0) return null;

  const panel = get(panels).find(p => p.id === panelId);
  if (!panel) return null;

  const rootIds = selectionRoots(panel.controls, ids);
  const rects = rootIds
    .map(id => ({ id, rect: controlPanelRect(panel.controls, id) }))
    .filter(entry => entry.rect);
  if (rects.length === 0) return null;

  const minX = Math.min(...rects.map(({ rect }) => rect.x)) - padding;
  const minY = Math.min(...rects.map(({ rect }) => rect.y)) - padding;
  const maxX = Math.max(...rects.map(({ rect }) => rect.x + rect.w)) + padding;
  const maxY = Math.max(...rects.map(({ rect }) => rect.y + rect.h)) + padding;

  // The container's layer governs the whole subtree — children render inside it, not by their own
  // layer — so a container built from controls that all share a layer has to join them. Landing on
  // Main instead moved the group to a different paint band, and nothing about the action said so.
  const memberLayers = new Set(rects
    .map(({ id }) => findControlById(panel.controls, id)?._children?.Core?.layer)
    .filter((name) => typeof name === 'string' && name));
  const container = createControlFromType('Container', {
    Transform: { x: Math.round(minX), y: Math.round(minY), width: Math.round(maxX - minX), height: Math.round(maxY - minY) },
    ...(memberLayers.size === 1 ? { Core: { layer: [...memberLayers][0] } } : {}),
  });
  const containerId = container._children.Core.id;

  panels.update(list =>
    list.map(p => {
      if (p.id !== panelId) return p;

      let controls = p.controls;
      const members = [];

      for (const { id, rect } of rects) {
        const { controls: without, removed } = removeControlFromTree(controls, id);
        if (!removed) continue;
        const member = deepClone(removed);
        if (member._children.Transform) {
          member._children.Transform.x = Math.round(rect.x - minX);
          member._children.Transform.y = Math.round(rect.y - minY);
        }
        members.push(member);
        controls = without;
      }

      if (!container._children.Children._children) container._children.Children._children = {};
      for (const member of members) {
        container._children.Children._children[member._children.Core.id] = member;
      }

      return { ...p, controls: [...controls, container], modified: true };
    })
  );

  selectComponent(containerId);
  return container;
}

/**
 * Dissolve a container: promote its children to the container's parent at
 * their panel-space positions, then delete the empty shell.
 */
export function ungroupContainer(id) {
  const panelId = get(resolvedActivePanelId);
  if (panelId == null || id == null) return;

  const promotedIds = [];

  panels.update(list =>
    list.map(p => {
      if (p.id !== panelId) return p;

      const container = findControlById(p.controls, id);
      if (!container || !isContainerControl(container)) return p;

      const parent = findParentOfControl(p.controls, id);
      const parentId = parent?._children?.Core?.id ?? null;

      const childRects = Object.values(container._children.Children._children ?? {})
        .filter(child => child?._children?.Core)
        .map(child => ({
          child,
          rect: controlPanelRect(p.controls, child._children.Core.id),
        }));

      const { controls: without, removed } = removeControlFromTree(p.controls, id);
      if (!removed) return p;

      let controls = without;
      for (const { child, rect } of childRects) {
        const promoted = deepClone(child);
        if (promoted._children.Transform && rect) {
          const local = panelToLocalPoint(controls, parentId, rect.x, rect.y);
          promoted._children.Transform.x = Math.round(local.x);
          promoted._children.Transform.y = Math.round(local.y);
        }
        controls = insertControlIntoTree(controls, parentId, promoted);
        promotedIds.push(promoted._children.Core.id);
      }

      return { ...p, controls, modified: true };
    })
  );

  if (promotedIds.length > 0) {
    selectedComponentIds.set(new Set(promotedIds));
    keyObjectId.set(null);
  }
}
