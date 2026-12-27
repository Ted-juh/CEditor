// Control sets, beyond colour: what a set says about a FAMILY of controls.
//
// A colour token changes a value the control already holds. A family patch changes what the
// control IS — a knob gets a body and a chicken-head pointer, a button gets tighter corners and a
// bead-blast finish — and the question is how that binds to a control the author may have edited.
//
// THE RULE. A family patch names properties and values. Each one is applied only where the control
// still holds its FACTORY default for that property — the value createControl gave it. An author
// who typed a colour, a radius or a size into a field has overridden the set for that property and
// keeps what they typed; everything they left alone follows the set. This is the "document is a
// diff against defaults" idea the .conspire format already runs on (stores/documentShape.js),
// applied at draw time: the set is, in effect, the defaults the document is a diff against, so a
// set switch redraws every control and keeps every deliberate edit. Nothing is written into the
// document — the resolved tree is what the canvas draws, `documentControl` is what edits go to.
//
// THE SHAPE. `set.families[controlType] = { component, parts, addParts }`:
//   component — `{ 'Background.Corners.radius': 6 }`: dotted paths from the control's sections,
//               exactly as a State's `patches.component` writes them.
//   parts     — `{ bodyCap: { visible: true, 'Layout.width': 72 } }`: per part, dotted paths from
//               the part node, as a State's `patches.parts` writes them.
//   addParts  — `{ jewel: { _type: 'Part', … } }`: whole parts the family adds when the control
//               has no part of that name (a jewel lamp, a guard). Not used by the pilot sets.
//   partsOnlyWhere — `{ 'Crossfader.handleStyle': 'blade', … }`: the parts and addParts apply only
//               where the control, with the component patch applied, holds every one of these
//               values. A set that draws a control with parts it makes from the control's own
//               fields names those fields here: an author who changed one of them keeps the
//               control drawn from its fields, as it was before the set had parts for it, rather
//               than getting the set's parts, which would ignore the change.
// A value may be a colour token reference ('{control.cap}'); the token resolver runs after this.
// A value may also go with another property (familyConditions.js): a plate's lettering applies only
// where the plate is drawn. Those are applied after the rest, against what the rest drew.
//
// PINS. The rule cannot see an author who chose the factory value itself: a set that hides a
// slider's ticks overrode an author who turned them back on, because "on" is the default and so
// looked untouched. `Core.setOverrides` lists the paths (as the patch names them, `Parts.<name>.`
// prefixed for a part) an author set on purpose; the set leaves those alone whatever they hold.
//
// Copy-on-write, like the token resolver: a control the set has nothing to say about comes back
// as the same object, and one it changes is copied only along the paths that changed.

import { labelShows, SHOWN_PART, withShownLettering } from '../utils/labelShows.js';
import { COMPONENT_TYPES, createControl } from './componentTypes.js';
import { SECTION_DEFAULTS } from './sectionDefaults.js';
import { BUILT_IN_CONTROL_SETS, isTokenReference, resolveColourValue, resolveControlTokens, resolveToken, getControlSet } from './controlSets.js';
import { GRAPHITE_SERIES, INSTRUMENT_TYPES, SERIES_ROLES } from './instrumentDesigns.js';
import { typeFamilies } from './controlSetRecipes.js';
import { deepClone } from '../utils/deepClone.js';
import { conditionOf } from './familyConditions.js';
import { withReadoutInCap } from './readoutInk.js';
import { withKeyCaptionOnPanel } from './keyCaption.js';

const pristineCache = new Map();

/**
 * The control as createControl makes it, one per type, shared and never mutated. Identity fields
 * are blanked so nothing compares equal to them by accident.
 */
export function pristineControlFor(controlType) {
  const type = String(controlType ?? '');
  if (!type || !COMPONENT_TYPES[type]) return null;
  if (!pristineCache.has(type)) {
    const control = createControl(type);
    control._children.Core.id = '';
    control._children.Core.name = '';
    pristineCache.set(type, control);
  }
  return pristineCache.get(type);
}

const isPlainObject = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);

function sameValue(left, right) {
  if (left === right) return true;
  if (Array.isArray(left) && Array.isArray(right)) {
    return left.length === right.length && left.every((item, i) => sameValue(item, right[i]));
  }
  if (!isPlainObject(left) || !isPlainObject(right)) return false;
  const keys = Object.keys(left);
  if (keys.length !== Object.keys(right).length) return false;
  return keys.every((key) => Object.hasOwn(right, key) && sameValue(left[key], right[key]));
}
/** Deep equality as the rule above uses it, for models/controlSetOwnership.js. */
export const sameControlValue = sameValue;

// A path step resolves through `_children` first, then a plain key — the convention every patch
// map in this codebase uses (interactionRuntime's setTreeValueAtPath, presetPatches).
function stepInto(node, key) {
  if (!node || typeof node !== 'object') return undefined;
  if (node._children && Object.hasOwn(node._children, key)) return node._children[key];
  if (Object.hasOwn(node, key)) return node[key];
  return undefined;
}

export function readControlPath(root, path) {
  let current = root;
  for (const key of String(path).split('.')) {
    current = stepInto(current, key);
    if (current === undefined) return undefined;
  }
  return current;
}

// What a missing intermediate node should be. A section or sub-section that the control lacks is
// created from its defaults so the renderer finds every sibling it expects (a part with no
// Effects gets the whole Effects section, not an Effects with only Material in it).
function defaultNodeFor(parentPath, key) {
  const tail = parentPath.length ? parentPath[parentPath.length - 1] : '';
  if (key === 'Effects' && (tail === 'Background' || tail === 'Border' || /Effects$/.test(key) === false)) {
    return deepClone(SECTION_DEFAULTS.Effects);
  }
  if (SECTION_DEFAULTS[key] && parentPath.length === 0) return deepClone(SECTION_DEFAULTS[key]);
  if (SECTION_DEFAULTS.Effects._children[key] && tail === 'Effects') return deepClone(SECTION_DEFAULTS.Effects._children[key]);
  return {};
}

/**
 * `root` with `value` written at `path`, copying only the nodes along the way. Where a node is
 * missing it is created (see defaultNodeFor); a missing node is placed under `_children` when
 * its parent has a `_children` map, as a plain key otherwise.
 */
export function writeControlPath(root, path, value) {
  const keys = String(path).split('.');
  const walk = (node, index, parentPath) => {
    const key = keys[index];
    const last = index === keys.length - 1;
    const base = isPlainObject(node) ? node : {};
    const inChildren = base._children && Object.hasOwn(base._children, key);
    const inPlain = Object.hasOwn(base, key);
    const existing = inChildren ? base._children[key] : (inPlain ? base[key] : undefined);
    const next = last
      ? deepClone(value)
      : walk(existing === undefined ? defaultNodeFor(parentPath, key) : existing, index + 1, [...parentPath, key]);
    if (!last && next === existing) return node;
    // A new key goes under `_children` when the parent keeps its children there and what is
    // being written is a node (a section, a part) rather than a value.
    const isNode = isPlainObject(next) && (next._type !== undefined || next._children !== undefined);
    if (inChildren || (!inPlain && base._children && (!last || isNode))) {
      return { ...base, _children: { ...base._children, [key]: next } };
    }
    return { ...base, [key]: next };
  };
  return walk(root, 0, []);
}

function applyPatchWhereDefault(target, pristine, patch, prefix, out, pinned) {
  const at = (path) => (prefix ? `${prefix}.${path}` : path);
  const apply = (path, value) => {
    if (pinned.has(at(path))) return;
    const current = readControlPath(target, path);
    const factory = readControlPath(pristine, path);
    // The author changed this one: it is theirs. (A property neither has counts as unchanged.)
    if (!sameValue(current, factory)) return;
    if (sameValue(current, value)) return;
    out = writeControlPath(out, at(path), value);
  };
  const dependent = [];
  for (const [path, value] of Object.entries(patch ?? {})) {
    if (conditionOf(value)) dependent.push([path, value]);
    else apply(path, value);
  }
  // Then the values that go with another property, against what was drawn above (familyConditions.js).
  for (const [path, value] of dependent) {
    const { path: anchor, is } = conditionOf(value);
    const chosen = sameValue(readControlPath(out, at(anchor)), is) ? value.value : value.otherwise;
    if (chosen !== undefined) apply(path, chosen);
  }
  return out;
}

/**
 * The family patch a set holds for a control type, or null: the set's `type` block (its fonts,
 * as families — controlSetRecipes.typeFamilies) with the set's own families over it. Computed
 * once per set object; this runs for every control on every draw.
 */
const familiesWithType = new WeakMap();
function effectiveFamilies(set) {
  if (!set || typeof set !== 'object') return null;
  if (familiesWithType.has(set)) return familiesWithType.get(set);
  const fromType = typeFamilies(set.type);
  const own = set.families && typeof set.families === 'object' ? set.families : {};
  let out;
  if (!Object.keys(fromType).length) {
    out = own;
  } else {
    out = { ...fromType };
    for (const [type, patch] of Object.entries(own)) {
      const base = fromType[type];
      if (!base || !patch || typeof patch !== 'object') { out[type] = patch; continue; }
      const parts = { ...(base.parts ?? {}) };
      for (const [part, paths] of Object.entries(patch.parts ?? {})) parts[part] = { ...(parts[part] ?? {}), ...paths };
      out[type] = { ...base, ...patch, component: { ...(base.component ?? {}), ...(patch.component ?? {}) }, parts };
      if (!Object.keys(out[type].component).length) delete out[type].component;
      if (!Object.keys(out[type].parts).length) delete out[type].parts;
    }
  }
  familiesWithType.set(set, out);
  return out;
}

export function familyPatchFor(set, controlType) {
  const patch = effectiveFamilies(set)?.[String(controlType ?? '')];
  return patch && typeof patch === 'object' ? patch : null;
}

/**
 * A control with its set's family patch applied under the rule above. Not a token resolution —
 * the values written may still be references; run resolveControlTokens after (or use
 * resolveControlForSet, which does both).
 */
export function resolveControlFamily(control, set, sources = {}) {
  set = controlSetForControl(control, set, sources);
  // Once the family has decided whether a button is a key: a key's caption stands on the panel, so
  // it is not lettered for a filled face when on (models/keyCaption.js). Here rather than with the
  // tokens, because Preview applies a control's states to its family-patched self (a set may
  // replace a state), and a caption colour a state has written is one nothing after can take back.
  return withKeyCaptionOnPanel(withSetVoices(patchFamily(control, set), set));
}

/** Whether `control` holds every value of `where` (a map of paths to values); true for none. */
function holdsEvery(control, where) {
  if (!isPlainObject(where)) return true;
  return Object.entries(where).every(([path, value]) => readControlPath(control, path) === value);
}

function patchFamily(control, set) {
  const type = control?._children?.Core?.controlType;
  if (type === 'Label' && labelShows(control)) return patchShownLabel(control, set);
  const family = familyPatchFor(set, type);
  if (!family) return control;
  const pristine = pristineControlFor(type);
  if (!pristine) return control;

  const overrides = control._children?.Core?.setOverrides;
  const pinned = new Set(Array.isArray(overrides) ? overrides : []);
  let out = applyPatchWhereDefault(control, pristine, family.component, '', control, pinned);
  if (!holdsEvery(out, family.partsOnlyWhere)) return out;

  const parts = control._children?.Parts?._children ?? {};
  const pristineParts = pristine._children?.Parts?._children ?? {};
  for (const [partName, patch] of Object.entries(family.parts ?? {})) {
    const part = parts[partName];
    const factory = pristineParts[partName];
    if (!part || !factory) continue;
    out = applyPatchWhereDefault(part, factory, patch, `Parts.${partName}`, out, pinned);
  }

  if (family.addParts && control._children?.Parts) {
    for (const [partName, node] of Object.entries(family.addParts)) {
      if (parts[partName] || !isPlainObject(node)) continue;
      out = writeControlPath(out, `Parts.${partName}`, { ...deepClone(node), name: partName });
    }
  }
  return out;
}

/**
 * A Label that shows something of a control (utils/labelShows.js) is lettered as the knob lettered
 * the same text when knobs drew their own: the set's patch for that part of the knob (labelValue for
 * a value, labelTitle for a name, labelMin for a min…), where the Label still has the lettering a
 * shown Label is made with (SHOWN_LETTERING). The Label family's own patch, for a Label with words
 * of its own, does not apply. Pinned paths (Core.setOverrides) are the author's, as everywhere.
 */
function patchShownLabel(control, set) {
  const shows = labelShows(control);
  const partPatch = familyPatchFor(set, 'Knob')?.parts?.[SHOWN_PART[shows]];
  const pristineLabel = pristineControlFor('Label');
  if (!partPatch || !pristineLabel) return control;
  const textPatch = Object.fromEntries(Object.entries(partPatch).filter(([path]) => path.startsWith('Text.')));
  if (!Object.keys(textPatch).length) return control;
  const pristine = { ...pristineLabel, _children: { ...pristineLabel._children, Text: withShownLettering(pristineLabel._children.Text, shows) } };
  const overrides = control._children?.Core?.setOverrides;
  const pinned = new Set(Array.isArray(overrides) ? overrides : []);
  return applyPatchWhereDefault(control, pristine, textPatch, '', control, pinned);
}

// The instruments, and the step sequencer's tracks. Not the Meter: its green, amber and red zones
// are levels (safe, hot, clipping), not voices, and read the same on every set.
const VOICED_TYPES = new Set([...INSTRUMENT_TYPES, 'StepSequencer']);
const sixDigit = (value) => {
  const text = String(value ?? '').trim().replace(/^#/, '').toUpperCase();
  return /^[0-9A-F]{6}$/.test(text) ? `FF${text}` : /^FF[0-9A-F]{6}$/.test(text) ? text : '';
};

/**
 * An instrument's lanes, slots, scenes and tracks carry a colour each, and the factory gives them
 * the palette's: the Macro's first assignment is Graphite's green because green IS the first
 * voice. One that still wears one of the six palette colours speaks that voice, and takes the
 * set's colour for it. A colour the author chose that is not one of the six is theirs and stays.
 * Graphite's series is the palette, so under Graphite nothing moves; and since this runs at draw
 * time, like the family patch, nothing is written into the document.
 */
function withSetVoices(control, set) {
  const type = control?._children?.Core?.controlType;
  const section = control?._children?.[type];
  if (!VOICED_TYPES.has(type) || !isPlainObject(section)) return control;
  const voices = new Map();
  GRAPHITE_SERIES.forEach((colour, i) => {
    const own = sixDigit(resolveToken(SERIES_ROLES[i], set));
    if (own && own !== colour) voices.set(colour, own);
  });
  if (!voices.size) return control;
  let changed = null;
  for (const [key, value] of Object.entries(section)) {
    if (!Array.isArray(value)) continue;
    let touched = false;
    const next = value.map((item) => {
      const own = isPlainObject(item) ? voices.get(sixDigit(item.colour)) : undefined;
      if (!own) return item;
      touched = true;
      return { ...item, colour: own };
    });
    if (touched) (changed ??= {})[key] = next;
  }
  if (!changed) return control;
  return { ...control, _children: { ...control._children, [type]: { ...section, ...changed } } };
}

/**
 * Everything a set does to a control, in the order it has to happen: the family patch first (it
 * may write token references), then the colour tokens. This is what the canvas draws, what the
 * build bakes, and what a script reads.
 */
export function resolveControlForSet(control, set, sources = {}) {
  set = controlSetForControl(control, set, sources);
  // After the family (it draws the knob's face), before the tokens: a knob's readout in its cap,
  // lettered to read on that face (models/readoutInk.js).
  return resolveControlTokens(withReadoutInCap(resolveControlFamily(control, set), set), set);
}

/**
 * The set a control is drawn with: the one pinned to it (Core.controlSetId), else the panel's. A
 * pin is looked up where getControlSet looks, `sources` being the panel's own sets and the
 * library: a control pinned to a set of your own (as the Apply window pins what is not to change)
 * looked among the built-ins only, and took the panel's set after all. A built-in pin survives
 * copying into another panel either way.
 */
export function controlSetForControl(control, panelSet, sources = {}) {
  return getControlSet(control?._children?.Core?.controlSetId, sources) ?? panelSet;
}

/**
 * The control as the inspector should show it: what is DRAWN. The family patch applied under the
 * rule, so a field reads the set's value wherever the set decides it (a slider's ticks, a label's
 * tracking) rather than the factory value it overrides; and where the family wrote a colour token
 * reference, the colour it resolves to, so a colour field shows the swatch that is painted. Colour
 * references the control itself holds are left as they are — the colour fields already show those
 * with the token's name. Copy-on-write: a control the set says nothing about comes back as itself.
 */
export function drawnForInspector(control, set, sources = {}) {
  set = controlSetForControl(control, set, sources);
  const drawn = resolveControlFamily(control, set);
  if (drawn === control) return control;
  const family = familyPatchFor(set, control?._children?.Core?.controlType);
  const paths = [
    ...Object.keys(family?.component ?? {}),
    ...Object.entries(family?.parts ?? {}).flatMap(([part, patch]) => Object.keys(patch ?? {}).map((path) => `Parts.${part}.${path}`)),
  ];
  let out = drawn;
  for (const path of paths) {
    const value = readControlPath(out, path);
    if (typeof value !== 'string' || !isTokenReference(value) || readControlPath(control, path) === value) continue;
    out = writeControlPath(out, path, resolveColourValue(value, set));
  }
  return out;
}

/**
 * Every path any built-in set's family patch can write for a control type, in the form the pins use
 * (`Parts.<name>.` in front for a part). A path outside it is one no set touches, so pinning it would
 * mean nothing.
 */
const patchableCache = new Map();
export function setPatchablePaths(controlType, extraSets = []) {
  const type = String(controlType ?? '');
  const collect = (sets, into) => {
    for (const set of sets) {
      const family = familyPatchFor(set, type);
      if (!family) continue;
      for (const path of Object.keys(family.component ?? {})) into.add(path);
      for (const [part, paths] of Object.entries(family.parts ?? {})) {
        for (const path of Object.keys(paths ?? {})) into.add(`Parts.${part}.${path}`);
      }
    }
    return into;
  };
  if (!patchableCache.has(type)) patchableCache.set(type, collect(BUILT_IN_CONTROL_SETS, new Set()));
  const base = patchableCache.get(type);
  return extraSets.length ? collect(extraSets, new Set(base)) : base;
}

/**
 * An author's edit, with the control's pins kept in step (see PINS above): writing a path a set can
 * patch back to its factory value pins it, since that is the one value the rule cannot tell from
 * "untouched"; writing anything else there unpins it, since the rule already keeps it. Returns the
 * patch itself when the pins do not change. Every inspector write goes through this
 * (stores/controls.js); programmatic writes — presets, resets, gestures — do not.
 */
export function withSetPins(control, patch, extraSets = []) {
  if (!patch || Object.hasOwn(patch, 'Core.setOverrides')) return patch;
  const type = control?._children?.Core?.controlType;
  const pristine = pristineControlFor(type);
  if (!pristine) return patch;
  const patchable = setPatchablePaths(type, extraSets);
  if (!patchable.size) return patch;
  const current = Array.isArray(control._children.Core.setOverrides) ? control._children.Core.setOverrides : [];
  const next = new Set(current);
  for (const [rawPath, value] of Object.entries(patch)) {
    const path = String(rawPath).replace(/\._children\./g, '.');
    if (!patchable.has(path)) continue;
    if (sameValue(value, readControlPath(pristine, path))) next.add(path);
    else next.delete(path);
  }
  if (next.size === current.length && current.every((path) => next.has(path))) return patch;
  return { ...patch, 'Core.setOverrides': [...next] };
}

/**
 * The patch that writes `value` at `path` as the author's own choice: the value, and the path
 * pinned against the control's set (see PINS above) so it stays even if it is the factory value.
 */
export function pinnedWrite(control, path, value) {
  const current = control?._children?.Core?.setOverrides;
  const list = Array.isArray(current) ? current : [];
  return list.includes(path)
    ? { [path]: value }
    : { [path]: value, 'Core.setOverrides': [...list, path] };
}
