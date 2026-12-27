import { writable, get } from 'svelte/store';
import { activePanel, resolvedActivePanelId, selectedComponentIds, updatePanel } from './panels.js';
import { controlSetForPanel, isColourKey, isTokenReference, makeTokenReference, resolveColourLiteral } from '../models/controlSets.js';
import { controlSetForControl } from '../models/controlSetFamilies.js';
import { controlSetLibrary } from './controlSetLibrary.js';
import {
  applyInspectorControlPatchesById, inspectorStateNameForPath, updateControlProperty, updateInspectorControlProperty,
  updateSelectedInspectorProperty,
} from './controls.js';
import { valueAtPath } from './controlTreeUtils.js';
import { findControlById } from '../utils/containment.js';
import { resolveStateScopedControl } from '../utils/interactionRuntime.js';
import { deepClone } from '../utils/deepClone.js';
import { stateEditScope } from './stateEditScope.js';

/**
 * Color target binding store.
 *
 * When a swatch is clicked anywhere in the UI, it registers a "target"
 * describing where to write color changes back to. The DisplayPanel's
 * ColorChooser reads this target and routes live updates to the right place.
 *
 * Target shape:
 *   { type: 'panel', prop: 'bgColour' }
 *   { type: 'panel', prop: 'gridColour' }
 *   { type: 'control', controlId: 'ctrl_1', path: 'Background.Fill.colour' }
 *   { type: 'callback', apply(hex), label?, cancel? }  — anything else; `cancel`, when given, is
 *       what the dock's Cancel calls instead of applying the colour it began with (the script
 *       editor's Values sidebar puts a script's original characters back that way)
 *   null  (no active target — default panel bgColour behavior)
 *
 * WHY A GLOBAL DOCK AND NOT AN ANCHORED POPOVER — a decision, recorded here because the review
 * that argued the other way has been deleted and this is the file the argument was about.
 *
 * The 2026-08-13 GUI review's S3 called this out as a structural problem: Canva, Figma and
 * Illustrator all anchor colour editing next to the thing being edited, while CONspire routes it
 * through a dock at the far end of the window that can push the edited object out of view. That
 * reading was accepted; the conclusion was not. The owner elected to KEEP colour and gradient
 * editing in the display panel, and the complaints that were really about the dock being unusable
 * — no label saying what is being edited, no Done, no Cancel, a target that outlived its selection
 * and silently repainted the wrong object, and 44% of the viewport for a colour picker — were
 * fixed in place instead. One editing surface for colour, everywhere, is the rule.
 *
 * The single exception is the gradient STOP, which gets components/StopColourPopover.svelte,
 * because editing a stop through the dock meant leaving the gradient editor and coming back —
 * the gradient itself was the thing being pushed off screen.
 *
 * So: if you are here to add an anchored colour popover for controls, this is not an oversight.
 * Reopen the decision deliberately.
 */
export const colorTarget = writable(null);

/**
 * Activate a color target and return the current color value.
 * Call this when a swatch is clicked.
 *
 * @param {object} target - The target descriptor
 * @param {string} currentColor - The current RRGGBB (6-char) or AARRGGBB (8-char) color
 * @returns {{ color: string, alpha: number }} Parsed color + alpha for the ColorChooser
 */
export function activateColorTarget(target, currentColor) {
  // A value linked to the control set ('{accent}') opens the chooser at the colour the active
  // set gives it. What the chooser writes back is a literal — which is what "override" means in
  // docs/design/control-sets.md: the link breaks for this property and nothing else.
  const literal = isTokenReference(currentColor)
    ? resolveColourLiteral(currentColor, controlSetForPanel(get(activePanel)), '333333')
    : currentColor;
  // Parse AARRGGBB or RRGGBB
  const hex = (literal || '333333').replace(/^#/, '');
  let color, alpha;
  if (hex.length === 8) {
    alpha = parseInt(hex.slice(0, 2), 16) / 255;
    color = hex.slice(2, 8);
  } else {
    alpha = 1;
    color = hex.slice(0, 6);
  }

  // Attach initial color to the target so DisplayPanel can sync
  colorTarget.set({ ...target, _initialRawColor: currentColor, _initialColor: color, _initialAlpha: alpha });

  return { color, alpha };
}

/** Arm a colour target owned by a state-aware property inspector. */
export function activateInspectorColorTarget(target, currentColor) {
  const stateName = target?.type === 'control'
    ? inspectorStateNameForPath(target.path)
    : '';
  return activateColorTarget({ ...target, _inspectorStateName: stateName, ...selectionTargetOf(target, stateName) }, currentColor);
}

/**
 * With several controls selected, a colour picked from the inspector goes on all of them, as the
 * inspector's typed fields always did; each one's own colour is kept so Cancel can give it back.
 *
 * Before, the dock painted only the control whose swatch was clicked. The SH-201 tutorial asks
 * for a thin grey border on 22 sections at once: the Border tab's thickness reached all 22, and
 * the colour picked from its Fill swatch reached one. The target is cleared when the selection
 * changes (below), so the selection it writes to is always the one it was armed for.
 */
function selectionTargetOf(target, stateName) {
  if (target?.type !== 'control' || !target.path) return {};
  const ids = get(selectedComponentIds);
  if (ids.size < 2 || !ids.has(target.controlId)) return {};
  const controls = get(activePanel)?.controls ?? [];
  const originals = new Map();
  for (const id of ids) {
    const control = findControlById(controls, id);
    if (!control) continue;
    const source = stateName ? resolveStateScopedControl(control, stateName) : control;
    originals.set(id, deepClone(valueAtPath(source, target.path)));
  }
  return { _selection: originals };
}

/**
 * Cancel for a target armed on a selection: every control gets its own colour back, in one
 * update. Returns false when the target is not one, and the caller restores it as before.
 */
export function restoreColorTargetSelection(target, dirty) {
  if (!target?._selection) return false;
  if (!dirty) return true;
  const patches = new Map();
  for (const [id, value] of target._selection) {
    if (value !== undefined) patches.set(id, { [target.path]: value });
  }
  applyInspectorControlPatchesById(patches);
  return true;
}

/**
 * Apply a color change from the ColorChooser to the active target.
 * Called by DisplayPanel's handleColorChange when a colorTarget is active.
 *
 * @param {string} hex - AARRGGBB (8-char) hex from ColorChooser
 */
export function applyColorToTarget(hex) {
  const target = get(colorTarget);
  if (!target) return;

  if (target.type === 'panel') {
    const panelId = get(resolvedActivePanelId);
    if (panelId == null) return;

    // All panel colour properties use AARRGGBB
    updatePanel(panelId, { [target.prop]: hex, modified: true });
  } else if (target.type === 'control') {
    // Control properties use AARRGGBB
    if (target._selection) {
      updateSelectedInspectorProperty(target.path, hex, target._inspectorStateName);
    } else if (Object.prototype.hasOwnProperty.call(target, '_inspectorStateName')) {
      updateInspectorControlProperty(target.controlId, target.path, hex, target._inspectorStateName);
    } else {
      updateControlProperty(target.controlId, target.path, hex);
    }
  } else if (target.type === 'callback' && typeof target.apply === 'function') {
    target.apply(hex);
  }
}

// --- Set colours (docs/design/changeable-control-sets.md, piece D1) ------------------------------
// The Colors dock offers the colour roles of the set the edited thing is drawn with. A role written
// in place of a colour ('{control.cap}') links the property to the set: the control, or a component's
// layer, is drawn with whatever that set gives the role, and follows a set switch. Any colour picked
// after that is a literal again, an override, as before.

/**
 * Whether a target can hold a role: a colour property of a control or a component's layer, or a
 * callback that says it writes one (`acceptsRoles`). Not the panel's own colours (the set has a
 * Surface role of its own) and not other callbacks, which expect a colour code.
 */
export function colorTargetAcceptsRoles(target) {
  if (!target) return false;
  if (target.type === 'control') {
    const key = String(target.path ?? '').split('.').pop() ?? '';
    return Boolean(target.controlId) && isColourKey(key);
  }
  return target.type === 'callback' && target.acceptsRoles === true;
}

/** The set a target's control is drawn with: its own, where it was given one, else the panel's. */
export function colorTargetSet(target, panel = get(activePanel)) {
  if (!panel) return null;
  const library = get(controlSetLibrary);
  const panelSet = controlSetForPanel(panel, library);
  const control = target?.controlId ? findControlById(panel.controls ?? [], target.controlId) : null;
  return control ? controlSetForControl(control, panelSet, { document: panel.controlSets ?? [], library }) : panelSet;
}

/** Link the target's colour to `role` of its set. Returns the colour the role gives, AARRGGBB. */
export function applyRoleToTarget(role) {
  const target = get(colorTarget);
  if (!colorTargetAcceptsRoles(target) || !role) return null;
  applyColorToTarget(makeTokenReference(role));
  return resolveColourLiteral(makeTokenReference(role), colorTargetSet(target), 'FF5B9BD5');
}

/** Return the exact pre-edit value only after the session made a live write. */
export function colorTargetRestoreValue(target, dirty) {
  return dirty && target?._initialRawColor != null ? target._initialRawColor : null;
}

/**
 * Clear the color target (go back to default behavior).
 */
export function clearColorTarget() {
  colorTarget.set(null);
}

// --- Target lifecycle -------------------------------------------------------
// A target is a live write-route into a specific property. It must not outlive
// the moment it was created for: changing the selection or switching panels
// used to leave the target armed, so reopening the dock and dragging a band
// silently repainted an object the user had long moved on from.
let selectionSeen = false;
selectedComponentIds.subscribe(() => {
  if (!selectionSeen) { selectionSeen = true; return; }
  if (get(colorTarget)) colorTarget.set(null);
});

let panelSeen = false;
resolvedActivePanelId.subscribe(() => {
  if (!panelSeen) { panelSeen = true; return; }
  if (get(colorTarget)) colorTarget.set(null);
});

let stateScopeSeen = false;
stateEditScope.subscribe(() => {
  if (!stateScopeSeen) { stateScopeSeen = true; return; }
  if (get(colorTarget)) colorTarget.set(null);
});
