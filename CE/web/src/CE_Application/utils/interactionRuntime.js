import { resolveTimedButtonConfig } from './timedButtonPreview.js';
import { curveIsIdentity, curveSpec, fractionToTravel } from './channelCurves.js';
import { deepClone } from './deepClone.js';
import { hasStates, statesChangeSomething } from './quietStates.js';
import { isChoiceGroupBehavior, isOptionState, selectedChoiceKeys } from './choiceGroupLayout.js';
import { setNestedValue } from '../stores/controlTreeUtils.js';
import { getEnumNormalizedValue, normalizeEnumValues, resolveEnumDefaultValue } from './enumBehavior.js';
import {
  formatRangeValue,
  getCurrentRangeValue,
  getRangeActiveHandle,
  getRangeEndValue,
  getRangeMax,
  getRangeMin,
  getRangeStartValue,
  isTwoValueRange,
  resolveRangeDisplayValue,
  snapRangeValue,
} from './rangeBehavior.js';
import {
  formatSliderNumericValue,
  formatSliderReadout,
  getSliderActiveHandle,
  getSliderDisplayValue,
  getSliderGeometry,
  getSliderLegalRangeForHandle,
  getSliderNormalizedValues,
  getSliderResolvedValues,
  getSliderValueMode,
  isSliderBehavior,
  isSliderDirty,
} from './sliderBehavior.js';
import { sliderValueToAngle } from './sliderGeometry.js';
import { decibelPosition } from './meterLayout.js';
import { materializeCustomComponent } from './customComponentMaterializer.js';
import { applyCustomInternalScale } from './customComponentScale.js';
import { attachBooleanInputs } from './booleanGroups.js';
import { applyActiveVariant, applyVariantPatches } from './customComponentVariants.js';
import { constrainCustomValues, customConditionMatches, sourcedCustomValues } from './customComponentInteraction.js';
import { clamp } from './primitives.js';
import { formatChannelValue } from './valueDisplayScale.js';
import { visibleChoiceRows, dependsOnId } from './dependentChoices.js';
import { easingToCss } from './easing.js';
// A cycle, and a safe one: keyframeAnimation.js reads readTrigger from here, and this file reads
// readKeyframes from there, each only when called — never while either module is loading.
import { readKeyframes, readValueAnimation, readEmit } from './keyframeAnimation.js';
import { readTextEffect } from './textEffects.js';
import { followUpsOf } from './animationFollowUps.js';

function getNodeChild(node, key) {
  return node?._children?.[key];
}

function getValueRows(control) {
  const rows = getNodeChild(control, 'Value')?.rows;
  return Array.isArray(rows) ? rows : [];
}

function getValueChannels(control) {
  return getNodeChild(control, 'ValueChannels')?._children ?? {};
}

function hasCheckedStateSignal(signals) {
  return signals?.checked === true || signals?.selectionActive === true;
}

function findDefaultRow(rows = []) {
  return rows.find((row) => row?.selectedByDefault === true && row?.enabled !== false && row?.isHeader !== true)
    ?? rows.find((row) => row?.enabled !== false && row?.isHeader !== true)
    ?? null;
}

function findRowByInternalValue(rows = [], value) {
  return rows.find((row) => row?.enabled !== false && row?.isHeader !== true
    && String(row?.internalValue ?? row?.id ?? '') === String(value ?? ''))
    ?? null;
}

function isRadioGroupControl(control) {
  return isChoiceGroupBehavior(getNodeChild(control, 'Behavior'));
}

function normalizeKey(value) {
  return String(value ?? '').trim().toLowerCase();
}

const KNOWN_STATE_PRECEDENCE = {
  hover: 10,
  focused: 20,
  checked: 30,
  mixed: 40,
  dragging: 50,
  pressed: 60,
  pending: 70,
  executed: 80,
  disabled: 90,
};

function isNumeric(value) {
  return typeof value === 'number' && Number.isFinite(value);
}

function numberOr(value, fallback) {
  const numeric = Number(value);
  return Number.isFinite(numeric) ? numeric : fallback;
}

function normalizeRange(value, min, max) {
  const span = max - min;
  if (!Number.isFinite(span) || Math.abs(span) < 0.000001) return 0;
  return (value - min) / span;
}

// The named easings live in utils/easing.js now, with the solver and the CSS writer beside them.
// Re-exported from here because ce.anim's tests pin the identity of THIS module's table: the panel
// and a script asking for "outCubic" have to read one object, not two that agree today.
export { EASING_BEZIERS, EASING_NAMES } from './easing.js';

export function treeValueAtPath(node, path) {
  if (!node || !path) return undefined;
  const parts = String(path).split('.');
  let current = node;
  for (const part of parts) {
    if (current?._children?.[part] !== undefined) {
      current = current._children[part];
      continue;
    }
    if (current?.[part] !== undefined) {
      current = current[part];
      continue;
    }
    return undefined;
  }
  return current;
}

function setTreeValueAtPath(node, path, value) {
  if (!node || !path) return;
  // A surface effect may exist only in a state. Use the editor's lazy templates
  // so Hover can create that target without first changing the base appearance.
  if (/^Background\.(?:Effects|Border\.Effects|Fill\.(?:Solid|Gradient|Image|Overlay)Effects)\./.test(path)) {
    setNestedValue(node, path, value);
    return;
  }
  const parts = String(path).split('.');
  let current = node;
  for (let index = 0; index < parts.length - 1; index += 1) {
    const key = parts[index];
    if (current?._children?.[key] !== undefined) {
      current = current._children[key];
      continue;
    }
    if (current?.[key] !== undefined) {
      current = current[key];
      continue;
    }
    return;
  }

  const finalKey = parts[parts.length - 1];
  if (current?._children?.[finalKey] !== undefined) {
    current._children[finalKey] = value;
  } else {
    current[finalKey] = value;
  }
}

/**
 * The value a signal source names ("value.normalized", "channel.cutoff.raw", …), read from
 * `signals`. The same reader bindings use, so an animation triggered by a source and a binding
 * driven by it agree about what that source is.
 */
export function readSignalSource(source, signals) {
  return evaluateBindingSource({ source }, signals ?? {});
}

function evaluateBindingSource(binding, signals) {
  const source = String(binding?.source ?? '');
  if (source.startsWith('channel.')) {
    return signals?.customChannels?.[source];
  }

  switch (binding?.source) {
    case 'value.raw':
      return signals.valueRaw;
    case 'value.normalized':
      return signals.valueNormalized;
    case 'value.start.raw':
      return signals.startValueRaw;
    case 'value.current.raw':
      return signals.currentValueRaw;
    case 'value.end.raw':
      return signals.endValueRaw;
    case 'value.start.normalized':
      return signals.startValueNormalized;
    case 'value.current.normalized':
      return signals.currentValueNormalized;
    case 'value.end.normalized':
      return signals.endValueNormalized;
    case 'value.display':
      return signals.valueDisplay;
    case 'value.start.display':
      return signals.startValueDisplay;
    case 'value.end.display':
      return signals.endValueDisplay;
    case 'value.bool':
      return signals.checked;
    case 'value.enum':
      return signals.valueEnum;
    case 'state.activeHandleIsStart':
      return signals.activeHandle === 'start';
    case 'state.activeHandleIsCurrent':
      return signals.activeHandle === 'current';
    case 'state.activeHandleIsEnd':
      return signals.activeHandle === 'end';
    case 'state.hover':
      return signals.hover;
    case 'state.pressed':
      return signals.pressed;
    case 'state.focused':
      return signals.focused;
    case 'state.dragging':
      return signals.dragging;
    case 'state.disabled':
      return signals.disabled;
    case 'state.checked':
      return hasCheckedStateSignal(signals);
    default:
      return undefined;
  }
}

/**
 * What a binding reads: its source, or, with `minus` naming another source, the source less that
 * one: a range's end less its start, how far apart its handles are and which way round. A `minus`
 * that reads nothing takes nothing off. Its Scale and its map apply to the difference.
 */
export function bindingSourceValue(binding, signals) {
  const value = evaluateBindingSource(binding, signals);
  const minus = String(binding?.minus ?? '').trim();
  if (!minus) return value;
  const less = Number(evaluateBindingSource({ source: minus }, signals));
  const read = Number(value);
  return Number.isFinite(read) && Number.isFinite(less) ? read - less : value;
}

function resolveBindingValue(binding, sourceValue) {
  if (binding?.mapMode === 'direct') {
    return sourceValue;
  }

  if (binding?.mapMode === 'format') {
    const multiplier = numberOr(binding?.multiplier, 1);
    const offset = numberOr(binding?.offset, 0);
    const precision = Math.max(0, Math.min(8, Math.round(numberOr(binding?.precision, 0))));
    const numeric = Number(sourceValue);
    const formatted = Number.isFinite(numeric)
      ? ((numeric * multiplier) + offset).toFixed(precision)
      : String(sourceValue ?? '');
    return `${binding?.prefix ?? ''}${formatted}${binding?.suffix ?? ''}`;
  }

  if (binding?.mapMode === 'figures') {
    // The source as a counter shows it (utils/meterParts.js meterFigures): times `multiplier`, to
    // `precision` decimals (0 to 3). With `character` set, that one figure ('' past the end); with
    // `length` set, only while the figures are that many characters long ('' otherwise). With
    // `length` and no `character`, a number instead: `outputMax` (1) while they are, `outputMin` (0)
    // while not, for a window that shows only for that many figures.
    const read = Number(sourceValue);
    // A meter's percentage on a decibel scale is of where the reading stands on it.
    const numeric = binding?.scale === 'db' && Number.isFinite(read) ? decibelPosition(read, binding?.dbFloor, binding?.dbCeil) : read;
    const precision = Math.max(0, Math.min(3, Math.round(numberOr(binding?.precision, 0))));
    const figures = (Number.isFinite(numeric) ? numeric * numberOr(binding?.multiplier, 1) : 0).toFixed(precision);
    const length = binding?.length == null || binding.length === '' ? null : Math.round(numberOr(binding.length, 0));
    const matches = length === null || figures.length === length;
    const character = binding?.character == null || binding.character === '' ? null : Math.round(numberOr(binding.character, 0));
    if (character === null && length !== null) return matches ? numberOr(binding?.outputMax, 1) : numberOr(binding?.outputMin, 0);
    if (!matches) return '';
    return character === null ? figures : (figures[character] ?? '');
  }

  if (binding?.mapMode === 'template') {
    const template = String(binding?.template ?? '{value}');
    return template.replaceAll('{value}', String(sourceValue ?? ''));
  }

  if (binding?.mapMode === 'boolean') {
    const boolValue = !!sourceValue;
    let resolved = boolValue ? binding.trueValue : binding.falseValue;
    if (binding?.invert) resolved = boolValue ? binding.falseValue : binding.trueValue;
    return resolved;
  }

  if (binding?.mapMode === 'enum') {
    const enumMap = binding?.enumMap ?? {};
    return enumMap?.[String(sourceValue ?? '')];
  }

  let numeric = Number(sourceValue);
  if (!Number.isFinite(numeric)) numeric = numberOr(binding?.inputMin, 0);
  // On a decibel scale (`scale: 'db'`, from `dbFloor` to `dbCeil`): the source, a fraction 0..1, is
  // first placed where a meter on that scale places it (meterLayout's decibelPosition).
  if (binding?.scale === 'db') numeric = decibelPosition(numeric, binding?.dbFloor, binding?.dbCeil);

  // Only inside (`band`): Out Max while the source is inside In Min to In Max (the upper end left
  // out), Out Min outside it. A meter's segment marked while its peak is in it.
  if (binding?.band === true) {
    const lo = Math.min(numberOr(binding?.inputMin, 0), numberOr(binding?.inputMax, 1));
    const hi = Math.max(numberOr(binding?.inputMin, 0), numberOr(binding?.inputMax, 1));
    const inside = Number.isFinite(Number(sourceValue)) && numeric >= lo && numeric < hi;
    return inside !== (binding?.invert === true) ? numberOr(binding?.outputMax, 100) : numberOr(binding?.outputMin, 0);
  }

  let inputMin = numberOr(binding?.inputMin, 0);
  let inputMax = numberOr(binding?.inputMax, 1);
  if (binding?.invert) {
    const flippedMin = inputMax;
    inputMax = inputMin;
    inputMin = flippedMin;
  }

  const normalized = normalizeRange(numeric, inputMin, inputMax);
  let resolved = numberOr(binding?.outputMin, 0)
    + (numberOr(binding?.outputMax, 100) - numberOr(binding?.outputMin, 0)) * normalized;

  if (binding?.clamp !== false) {
    const min = Math.min(numberOr(binding?.outputMin, 0), numberOr(binding?.outputMax, 100));
    const max = Math.max(numberOr(binding?.outputMin, 0), numberOr(binding?.outputMax, 100));
    resolved = clamp(resolved, min, max);
  }
  if (binding?.round === true) {
    resolved = Math.round(resolved);
  }
  return resolved;
}

function stateSignalValue(key, signals) {
  switch (key) {
    case 'hover': return signals.hover;
    case 'pressed': return signals.pressed;
    case 'focused': return signals.focused;
    case 'dragging': return signals.dragging;
    case 'disabled': return signals.disabled;
    case 'checked': return hasCheckedStateSignal(signals);
    case 'mixed': return signals.mixed;
    case 'value': return signals.valueRaw;
    case 'valueNormalized': return signals.valueNormalized;
    case 'valueEnum': return signals.valueEnum;
    case 'activeHandle': return signals.activeHandle;
    default:
      if (String(key ?? '').startsWith('channel.')) return signals?.customChannels?.[key];
      return signals[key];
  }
}

// The control's own value, by the names `when` reads it by (stateSignalValue), so a rule can compare
// it: `value > 64`, `valueNormalized >= 0.5`. A rule had no name for it, and one naming it compared
// nothing and was never true. A channel of the same name keeps it: a custom control's `value`
// channel is what such a rule has always meant there.
export const STATE_RULE_VALUE_NAMES = ['value', 'valueNormalized', 'valueEnum'];

// Flat name -> value map for state rules: the control's value, then bare channel names with their
// raw values over it, and interaction flags so rules like `hover == true` work.
function stateRuleValues(signals) {
  const values = {
    value: signals?.valueRaw,
    valueNormalized: signals?.valueNormalized,
    valueEnum: signals?.valueEnum,
  };
  for (const [key, value] of Object.entries(signals?.customChannels ?? {})) {
    const match = /^channel\.([^.]+)\.raw$/.exec(key);
    if (match) values[match[1]] = value;
  }
  for (const flag of ['hover', 'pressed', 'focused', 'dragging', 'disabled', 'checked', 'mixed']) {
    values[flag] = signals?.[flag] === true;
  }
  return values;
}

function evaluateState(state, signals) {
  if (!state || state.enabled === false) return false;
  // Optional compound condition over channels/flags (`level > 0.5 && mode == 'A'`),
  // evaluated with the same language links and hit zones use. ANDed with `when`
  // so flag toggles and a rule can be combined.
  const rule = String(state.rule ?? '').trim();
  if (rule && !customConditionMatches(rule, stateRuleValues(signals))) return false;
  const when = state.when ?? {};
  return Object.entries(when).every(([key, expected]) => {
    const actual = stateSignalValue(key, signals);
    // "Is this zone among the focused ones" — the one list-valued signal a state asks about.
    if (key === 'focusedCustomHitZones') return Array.isArray(actual) && actual.includes(expected);
    if (Array.isArray(expected)) return expected.includes(actual);
    return actual === expected;
  });
}

function applyPatchMap(target, patchMap = {}) {
  for (const [path, value] of Object.entries(patchMap ?? {})) {
    setTreeValueAtPath(target, path, deepClone(value));
  }
}

/** Whether a state's condition holds for these signals: what decides it is active. */
export const stateMatches = evaluateState;

/** A state's patch map laid onto a tree, as a state is laid onto its control (paths, `_children`). */
export const applyStatePatchMap = applyPatchMap;

/**
 * A States section's children in the order their patches are laid down, later winning: the known
 * interaction states by KNOWN_STATE_PRECEDENCE (hover first, disabled last), then the section's own
 * `priority`, then the rest. Every child, whether or not its condition holds.
 */
export function statesInPrecedence(statesSection) {
  const priority = Array.isArray(statesSection?.priority)
    ? statesSection.priority.map((value) => normalizeKey(value))
    : [];
  const rank = ([name, state]) => {
    const key = normalizeKey(name ?? state?.name);
    const known = KNOWN_STATE_PRECEDENCE[key];
    const index = priority.indexOf(key);
    return known ?? (index === -1 ? Number.MAX_SAFE_INTEGER : 200 + index);
  };
  return Object.entries(statesSection?._children ?? {}).sort((left, right) => rank(left) - rank(right));
}

function applyStatePatches(control, state) {
  const patches = state?.patches ?? {};
  applyPatchMap(control, patches.component);
  const partsSection = getNodeChild(control, 'Parts');
  for (const [partName, patchMap] of Object.entries(patches.parts ?? {})) {
    const partNode = partsSection?._children?.[partName];
    if (!partNode) continue;
    applyPatchMap(partNode, patchMap);
  }
}

export function resolveStateScopedControl(control, stateName = '') {
  if (!control || !stateName) return control;

  const state = getNodeChild(control, 'States')?._children?.[stateName];
  if (!state) return control;

  const resolved = deepClone(control);
  applyStatePatches(resolved, state);
  const resolvedValue = getNodeChild(resolved, 'Value');
  if (resolvedValue) {
    resolvedValue.__segmentPreviewState = stateName;
  }
  return resolved;
}

// --- Animations -------------------------------------------------------------------------------
// What each target path animates. A target is either on a part ("Parts.<name>.<path>") or on the
// control itself, and each path fills one BUCKET — a group of CSS properties the renderers give
// one shared transition. utils/animationModel.js reads these same tables to tell the editor which
// targets do something, so there is one list and not a copy of it.

export const PART_PATH_BUCKETS = {
  'Layout.x': 'transform',
  'Layout.y': 'transform',
  'Layout.offsetX': 'transform',
  'Layout.offsetY': 'transform',
  'Layout.rotation': 'transform',
  'Layout.scale': 'transform',
  // How far a fader cap stands out toward you, drawn as a scale about its centre (SliderFamilyRenderer
  // capLiftStyle): the Slider's Lift and Grip.
  'Layout.lift': 'transform',
  opacity: 'opacity',
  'Layout.width': 'size',
  'Layout.height': 'size',
  'Background.Fill.colour': 'colour',
  'Background.Border.colour': 'colour',
  'Text.Fill.colour': 'colour',
  // A fill's gradient eases on the colour timing: its angle, centre and stops are registered
  // properties (utils/gradientPaint.js), listed with the colours in utils/transitionCss.js.
  'Background.Fill.gradient': 'colour',
  // A state that shows or hides a part — a tab group swapping its pages — used to make it pop. With
  // this target it fades: the renderer keeps such a part mounted while hidden, so there is a
  // `visibility: hidden; opacity: 0` to ease to and from (utils/transitionCss.js).
  visible: 'visibility',
  // An arc layer's sweep and start, which a value moves (a knob's value arc, a meter's fill). They
  // are drawn as SVG attributes, which CSS cannot ease, so InteractivePartRenderer eases them in JS
  // on this bucket's timing.
  'meta.arcTrack.sweepAngle': 'size',
  'meta.arcTrack.startAngle': 'size',
};

export const ROOT_PATH_BUCKETS = {
  'Transform.scale': 'transform',
  'Transform.rotation': 'transform',
  'Transform.opacity': 'opacity',
  'Background.Fill.colour': 'colour',
  'Background.Border.colour': 'colour',
  'Text.Fill.colour': 'colour',
  'Background.Fill.gradient': 'colour',
};

/**
 * A target's `properties` list names buckets directly, which is how a target on a path missing from
 * the tables can still animate. The three CSS names are what the properties panel has always written
 * for its two colour choices; for years they named a bucket that did not exist, and now they name
 * the one that does, so a control saved with "Fill colour" starts working without being edited.
 */
export const BUCKET_HINTS = {
  transform: 'transform',
  opacity: 'opacity',
  size: 'size',
  colour: 'colour',
  color: 'colour',
  'background-color': 'colour',
  'border-color': 'colour',
  visibility: 'visibility',
};

/** The buckets a target on the control itself can fill. The root has no size bucket. */
export const ROOT_BUCKETS = ['transform', 'opacity', 'colour'];

export const ANIMATION_BUCKETS = ['transform', 'opacity', 'size', 'colour', 'visibility'];

/**
 * Where a target lands: `{ part, buckets }`, with part '' for the control itself. Null when the
 * path is empty or names "Parts." without a part; an empty bucket list when nothing it says is
 * animatable.
 */
export function targetBuckets(target) {
  const path = String(target?.path ?? '').trim();
  if (!path) return null;
  const hinted = (Array.isArray(target?.properties) ? target.properties : [])
    .map((hint) => BUCKET_HINTS[String(hint)])
    .filter(Boolean);
  if (path.startsWith('Parts.')) {
    const [, partName, ...rest] = path.split('.');
    if (!partName) return null;
    const byPath = PART_PATH_BUCKETS[rest.join('.')];
    return { part: partName, buckets: [...new Set([byPath, ...hinted].filter(Boolean))] };
  }
  const byPath = ROOT_PATH_BUCKETS[path];
  return {
    part: '',
    buckets: [...new Set([byPath, ...hinted].filter((bucket) => bucket && ROOT_BUCKETS.includes(bucket)))],
  };
}

const normalizeStateList = (list) => (Array.isArray(list) ? list : [])
  .map((value) => normalizeKey(value))
  .filter(Boolean);

/** One animation's trigger, read once. Every field has the default the editor shows. */
export function readTrigger(animation) {
  const trigger = animation?.trigger ?? {};
  const type = String(trigger.type ?? 'stateChange');
  return {
    type,
    from: normalizeStateList(trigger.from),
    to: normalizeStateList(trigger.to),
    // Leaving the `to` state plays the animation too, unless switched off. That is how a hover lift
    // settles back when the pointer leaves, which every control did before triggers were read.
    reverse: trigger.reverse !== false,
    source: String(trigger.source ?? 'value.normalized'),
    origin: ['user', 'external'].includes(trigger.origin) ? trigger.origin : 'any',
    every: Math.max(1, Math.round(Number(trigger.every) || 1)),
    event: String(trigger.event ?? ''),
    // Plays when a state in `from` is LEFT (transitionSelection.js, rule 1). The States tab's
    // Leaving slot writes it: "to default" cannot say "leaving hover" on a knob, which is never in
    // the default state — ActiveHandleCurrent is active at rest. 2026-11-24.
    leaving: trigger.leaving === true,
    // valueStep: how many steps the range is cut into; 0, the control's own (stepsOfControl).
    steps: Math.max(0, Math.min(400, Math.round(Number(trigger.steps) || 0))),
    // level: the line a meter's level crosses, 0 to 1 along its scale, and the way that counts.
    at: Number.isFinite(Number(trigger.at)) && trigger.at !== null && trigger.at !== '' ? Math.max(0, Math.min(1, Number(trigger.at))) : 0.9,
    way: ['up', 'down', 'both'].includes(trigger.way) ? trigger.way : 'up',
  };
}

/**
 * How many steps a control's range is cut into, for a step trigger that names none: its own step
 * (Behavior.step over min..max) when that gives 2 to 400 of them, else 20.
 */
export function stepsOfControl(control) {
  const behavior = getNodeChild(control, 'Behavior') ?? {};
  const span = Number(behavior.max ?? 1) - Number(behavior.min ?? 0);
  const step = Number(behavior.step);
  const steps = Number.isFinite(span) && step > 0 ? Math.round(span / step) : NaN;
  return steps >= 2 && steps <= 400 ? steps : 20;
}

/**
 * The animation timing as a CSS transition value: "<duration>ms <easing> <delay>ms".
 * `timeScale` stretches both times — the editor's slow-motion preview, never the panel itself.
 */
export function animationTiming(animation, timeScale = 1) {
  const scale = Number.isFinite(Number(timeScale)) && Number(timeScale) > 0 ? Number(timeScale) : 1;
  const duration = Math.max(0, numberOr(animation?.duration, 120)) * scale;
  const delay = Math.max(0, numberOr(animation?.delay, 0)) * scale;
  return `${Math.round(duration)}ms ${easingToCss(animation)} ${Math.round(delay)}ms`;
}

function buildTransitionCatalog(control, previewSession) {
  const animations = getNodeChild(control, 'Animations');
  const enabled = animations?.enabled !== false && previewSession?.animationsEnabled !== false;
  const rootTransitions = new Map();
  const partTransitions = new Map();
  const entries = [];
  const reducedMotion = previewSession?.reducedMotion === true;
  if (!enabled) {
    return { enabled: false, reducedMotion, rootTransitions, partTransitions, entries };
  }

  const timeScale = previewSession?.animationTimeScale;
  let order = 0;
  for (const [key, animation] of Object.entries(animations?._children ?? {})) {
    if (!animation || typeof animation !== 'object' || animation.enabled === false) continue;
    // `keyframes` is the second kind, which runs a shape of its own (a pulse, a blink) rather than
    // easing between two styles; buildKeyframeCatalog below reads those. Every other kind —
    // including a word typed into the properties panel's free text box — is a transition, exactly
    // as before.
    if (String(animation.kind ?? '') === 'keyframes') continue;
    // `sequence` is the third: tracks of keyframes along a time axis, whose values the sequence
    // player drives itself (utils/keyframePlayer.js). A CSS transition on top would ease what is
    // already eased.
    if (String(animation.kind ?? '') === 'sequence') continue;
    const transition = animationTiming(animation, timeScale);
    const scale = Number(timeScale) > 0 ? Number(timeScale) : 1;
    const entry = {
      name: String(animation.name ?? key),
      order: order++,
      css: transition,
      // How long a transition this entry starts can still be running — the tracker keeps it in
      // place that long rather than cutting it off on the next unrelated change.
      span: (Math.max(0, numberOr(animation.duration, 120)) + Math.max(0, numberOr(animation.delay, 0))) * scale,
      trigger: readTrigger(animation),
      root: new Set(),
      parts: new Map(),
    };
    for (const target of animation.targets ?? []) {
      const landing = targetBuckets(target);
      if (!landing || !landing.buckets.length) continue;
      if (landing.part) {
        const bucket = partTransitions.get(landing.part) ?? { transform: null, opacity: null, size: null, colour: null, visibility: null };
        const set = entry.parts.get(landing.part) ?? new Set();
        for (const name of landing.buckets) { bucket[name] = transition; set.add(name); }
        partTransitions.set(landing.part, bucket);
        entry.parts.set(landing.part, set);
      } else {
        for (const name of landing.buckets) { rootTransitions.set(name, transition); entry.root.add(name); }
      }
    }
    if (entry.root.size || entry.parts.size) entries.push(entry);
  }

  // rootTransitions / partTransitions are every animation at once, the last one winning a shared
  // bucket — what the runtime COULD animate. Which one actually plays depends on what changed, and
  // that needs the previous frame: utils/transitionSelection.js picks from `entries`.
  return { enabled: true, reducedMotion, rootTransitions, partTransitions, entries };
}

/**
 * The keyframe animations a control plays — the second kind, which runs frames of its own rather
 * than easing between two styles (utils/keyframeAnimation.js). The same switches as transitions:
 * the section's, the preview's Animations switch and its Reduced motion, and slow motion. Which of
 * them is playing at any moment needs the frame before, so a player beside the transition tracker
 * decides that, in the renderer.
 */
/**
 * A text effect (utils/textEffects.js) as the keyframe player plays it: the same triggers, the same
 * runs and restarts, with `text` holding the effect instead of frames. Its span is how long a run is
 * busy for a value trigger, which needs a number before the text is known; a generous one.
 */
function textEffectEntry(animation, key, timeScale) {
  const effect = readTextEffect(animation, key, { timeScale });
  if (!effect) return null;
  return {
    name: effect.name,
    text: effect,
    moves: false,
    part: effect.part,
    trigger: effect.trigger,
    iterations: effect.iterations,
    frames: [],
    span: effect.iterations === 'infinite' ? Infinity : effect.delay + effect.duration * effect.iterations + effect.stagger * 24,
  };
}

/** How long a timed button must be held, or waits for its next click: a hold entry's duration. */
function holdTiming(control, entry, timeScale = 1) {
  const config = resolveTimedButtonConfig(getNodeChild(control, 'Behavior') ?? {});
  const scale = Number(timeScale) > 0 ? Number(timeScale) : 1;
  const duration = (config.subtype === 'double_click' ? config.clickWindow : config.holdDuration) * scale;
  return { duration, iterations: 1, span: (entry.delay ?? 0) + duration };
}

function buildKeyframeCatalog(control, previewSession) {
  const animations = getNodeChild(control, 'Animations');
  const enabled = animations?.enabled !== false && previewSession?.animationsEnabled !== false;
  const reducedMotion = previewSession?.reducedMotion === true;
  if (!enabled) return { enabled: false, reducedMotion, entries: [] };
  const entries = [];
  for (const [key, animation] of Object.entries(animations?._children ?? {})) {
    const entry = readKeyframes(animation, key, { timeScale: previewSession?.animationTimeScale })
      ?? textEffectEntry(animation, key, previewSession?.animationTimeScale)
      ?? readValueAnimation(animation, key, { timeScale: previewSession?.animationTimeScale })
      ?? readEmit(animation, key, { timeScale: previewSession?.animationTimeScale });
    if (!entry) continue;
    // A step trigger that names no count steps as the control does.
    if (entry.trigger?.type === 'valueStep' && !entry.trigger.steps) entry.trigger = { ...entry.trigger, steps: stepsOfControl(control) };
    // A keyframe animation on a hold plays once, over the button's own hold (or, for a double-click
    // one, its wait for the next click): its own duration is not asked for. A text effect or a word
    // keeps its own.
    if (entry.trigger?.type === 'hold' && entry.frames?.length) Object.assign(entry, holdTiming(control, entry, previewSession?.animationTimeScale));
    // Set off again while it plays, and its state ending, whatever its kind (utils/animationFollowUps.js).
    Object.assign(entry, followUpsOf(animation, { timeScale: previewSession?.animationTimeScale }));
    entries.push(entry);
  }
  return { enabled: true, reducedMotion, entries };
}

/** The channel entries of a keyframe overlay, apart from the ones that patch the look. */
const CHANNEL_OVERLAY = /^ValueChannels\.([^.]+)$/;
function splitKeyframeOverlay(overlay) {
  if (!overlay) return { channelOverrides: null, lookOverlay: null };
  let channelOverrides = null;
  let lookOverlay = null;
  for (const [path, value] of Object.entries(overlay)) {
    const match = CHANNEL_OVERLAY.exec(path);
    if (match) (channelOverrides ??= {})[match[1]] = value;
    else (lookOverlay ??= {})[path] = value;
  }
  return { channelOverrides, lookOverlay };
}

function createEmptyRuntime(signals = {}) {
  return {
    signals,
    activeStates: [],
    transitions: {
      enabled: false,
      rootTransitions: new Map(),
      partTransitions: new Map(),
      entries: [],
    },
    keyframes: { enabled: false, reducedMotion: false, entries: [] },
  };
}

export function serializeInteractionRuntime(runtime = {}) {
  const rootTransitions = Object.fromEntries(runtime?.transitions?.rootTransitions?.entries?.() ?? []);
  const partTransitions = Object.fromEntries(runtime?.transitions?.partTransitions?.entries?.() ?? []);

  return {
    signals: runtime?.signals ?? {},
    activeStates: Array.isArray(runtime?.activeStates) ? [...runtime.activeStates] : [],
    transitions: {
      enabled: runtime?.transitions?.enabled === true,
      rootTransitions,
      partTransitions,
    },
  };
}

function resolveSliderInteractionContext(control, previewSession = {}) {
  const core = getNodeChild(control, 'Core');
  const behavior = getNodeChild(control, 'Behavior');
  const values = getSliderResolvedValues(behavior, previewSession);
  const normalizedValues = getSliderNormalizedValues(behavior, previewSession);
  const geometry = getSliderGeometry(behavior);
  const valueMode = getSliderValueMode(behavior);
  const activeHandle = getSliderActiveHandle(behavior, previewSession);
  const legalRange = getSliderLegalRangeForHandle(behavior, previewSession, activeHandle);
  const primaryValue = values?.[activeHandle] ?? values.current;
  const primaryNormalized = normalizedValues?.[activeHandle] ?? normalizedValues.current;
  const startAngle = sliderValueToAngle(behavior, values.start);
  const currentAngle = sliderValueToAngle(behavior, values.current);
  const endAngle = sliderValueToAngle(behavior, values.end);
  const direction = String(behavior?.direction ?? '').trim().toLowerCase();
  const crossesSeam = geometry === 'circular'
    && behavior?.allowWrapAround === true
    && (
      (direction === 'ccw' && normalizedValues.end > normalizedValues.start)
      || (direction !== 'ccw' && normalizedValues.end < normalizedValues.start)
    );

  return {
    family: 'range',
    role: 'slider',
    valueType: String(behavior?.valueType ?? 'float'),
    geometry,
    valueMode,
    activeHandle,
    primaryRole: activeHandle,
    valueRaw: primaryValue,
    valueDisplay: formatSliderReadout(behavior, previewSession),
    valueInputDisplay: getSliderDisplayValue(behavior, previewSession),
    valueEnum: '',
    valueNormalized: primaryNormalized,
    startValueRaw: values.start,
    currentValueRaw: values.current,
    endValueRaw: values.end,
    startValueNormalized: normalizedValues.start,
    currentValueNormalized: normalizedValues.current,
    endValueNormalized: normalizedValues.end,
    rangeSpan: Math.abs(values.end - values.start),
    rangeSpanNormalized: Math.abs(normalizedValues.end - normalizedValues.start),
    bandMidpoint: (values.start + values.end) / 2,
    bandMidpointNormalized: (normalizedValues.start + normalizedValues.end) / 2,
    isDirty: isSliderDirty(behavior, previewSession),
    legalMin: legalRange.min,
    legalMax: legalRange.max,
    startAngle,
    currentAngle,
    endAngle,
    crossesSeam,
    ariaValueNow: primaryValue,
    ariaValueMin: legalRange.min,
    ariaValueMax: legalRange.max,
    ariaValueText: `${activeHandle}: ${formatSliderNumericValue(behavior, primaryValue)}`,
    hover: previewSession?.hover === true,
    pressed: previewSession?.pressed === true,
    focused: previewSession?.focused === true,
    dragging: previewSession?.dragging === true,
    disabled: previewSession?.disabled === true || core?.enabled === false,
    checked: false,
    selectionActive: false,
    mixed: false,
    pending: previewSession?.pending === true,
    executed: previewSession?.executed === true,
    animationsEnabled: previewSession?.animationsEnabled !== false,
    reducedMotion: previewSession?.reducedMotion === true,
    highContrast: previewSession?.highContrast === true,
  };
}

function normalizeCustomChannelValue(channel = null, rawValue = 0) {
  const type = String(channel?.type ?? 'float').trim().toLowerCase();
  if (type === 'bool' || type === 'boolean') return rawValue === true ? 1 : 0;
  if (type === 'enum' || type === 'text' || type === 'note' || type === 'array') return 0;

  const min = numberOr(channel?.min, 0);
  const max = Math.max(min, numberOr(channel?.max, min + 1));
  const numeric = numberOr(rawValue, numberOr(channel?.defaultValue, min));
  const fraction = clamp(normalizeRange(numeric, min, max), 0, 1);
  // Where the control is drawn is its travel, through the channel's curve (utils/channelCurves.js):
  // a pointer bound to `.normalized` turns as far as the knob was turned, not as far as the value went.
  const mode = channel?.curve?.mode;
  if (!mode || mode === 'linear') return fraction;
  const spec = curveSpec(channel);
  return curveIsIdentity(spec) ? fraction : fractionToTravel(spec, fraction);
}

function resolveCustomComponentInteractionContext(control, previewSession = {}) {
  const core = getNodeChild(control, 'Core');
  const channels = getValueChannels(control);
  // A value that takes it from another of the component's (`valueSource: 'channel:<name>'`) follows
  // it here, wherever the component is drawn; the panel fills a panel control's in before this.
  const constrainedCustomValues = constrainCustomValues(control, sourcedCustomValues(control, previewSession?.customValues ?? {}));
  const mainChannel = channels.mainValue
    ?? Object.values(channels).find((channel) => ! ['enum', 'array'].includes(String(channel?.type ?? '').trim().toLowerCase()))
    ?? Object.values(channels)[0]
    ?? null;
  const modeChannel = channels.mode ?? null;
  const overrideValue = previewSession?.valueOverrideEnabled === true
    ? previewSession?.valueOverride
    : constrainedCustomValues?.mainValue;
  const rawValue = overrideValue ?? mainChannel?.currentValue ?? mainChannel?.defaultValue ?? 0;
  const valueNormalized = previewSession?.valueOverrideEnabled === true
    ? normalizeCustomChannelValue(mainChannel, rawValue)
    : numberOr(previewSession?.customNormalizedValue, normalizeCustomChannelValue(mainChannel, rawValue));
  const modeValue = constrainedCustomValues?.mode ?? modeChannel?.currentValue ?? modeChannel?.defaultValue ?? '';

  const channelSignals = {};
  for (const [name, channel] of Object.entries(channels)) {
    const channelRaw = constrainedCustomValues?.[name] ?? channel?.currentValue ?? channel?.defaultValue;
    channelSignals[`channel.${name}.raw`] = channelRaw;
    channelSignals[`channel.${name}.normalized`] = normalizeCustomChannelValue(channel, channelRaw);
    // The travel from the centre, -1 to 1: what a Bipolar channel's artwork grows from (a value
    // arc both ways from the top). Every scalar channel has it; the binding Source offers it for
    // Bipolar ones (utils/bindingSourceOptions.js).
    channelSignals[`channel.${name}.bipolar`] = (channelSignals[`channel.${name}.normalized`] * 2) - 1;
    // A channel that holds its peak (`peakHold`, a meter's: hold time, fall rate): the peak the
    // preview has held (PanelPreviewSurface), or, where nothing is running, what the meter it came
    // from shows then: the value itself (a device meter's clip lamp), or nothing (a plain meter's
    // marker, `idle: 'none'`).
    if (channel?.peakHold) {
      const held = Number(previewSession?.customPeaks?.[name]);
      channelSignals[`channel.${name}.peak`] = Number.isFinite(held)
        ? held
        : (String(channel.peakHold.idle ?? 'value') === 'none' ? undefined : channelSignals[`channel.${name}.normalized`]);
    }
    // The channel's own formatting AND its display scale — a knob bound to a parameter stored
    // 61..67 and printed -3..+3 read 64 here where the instrument reads 0. String(raw) also threw
    // away the channel's prefix/suffix/unit/precision, which nothing had ever applied.
    channelSignals[`channel.${name}.display`] = formatChannelValue(channel, channelRaw);
    // Array channels (§12.3) additionally expose their items — whole and
    // per-index — so generators and bindings can target item i directly
    // (`channel.<name>.items`, `channel.<name>.<i>.raw|.normalized`).
    // Object-item channels (itemFields) get `.items`, `.count`, and per-index
    // raw objects; per-index normalization only applies to scalar items.
    if (String(channel?.type ?? '').trim().toLowerCase() === 'array') {
      const items = Array.isArray(channelRaw) ? channelRaw : (Array.isArray(channel?.items) ? channel.items : []);
      channelSignals[`channel.${name}.items`] = items;
      channelSignals[`channel.${name}.count`] = items.length;
      const objectItems = !!channel?.itemFields;
      const itemMin = numberOr(channel?.min, 0);
      const itemMax = Math.max(itemMin, numberOr(channel?.max, itemMin + 1));
      const span = Math.max(0.000001, itemMax - itemMin);
      items.forEach((item, index) => {
        channelSignals[`channel.${name}.${index}.raw`] = item;
        if (!objectItems) {
          channelSignals[`channel.${name}.${index}.normalized`] = clamp((numberOr(item, itemMin) - itemMin) / span, 0, 1);
        }
      });
    }
  }

  return {
    family: 'custom',
    role: 'component',
    valueType: String(mainChannel?.type ?? 'float'),
    valueRaw: rawValue,
    valueDisplay: formatChannelValue(mainChannel, rawValue),
    valueEnum: String(modeValue ?? ''),
    valueNormalized,
    customChannels: channelSignals,
    arpeggiator: constrainedCustomValues?.__arpeggiator ?? null,
    mode: modeValue,
    activeCustomBehavior: previewSession?.activeCustomBehavior ?? '',
    activeCustomHitZone: previewSession?.activeCustomHitZone ?? '',
    hoveredCustomBehavior: previewSession?.hoveredCustomBehavior ?? '',
    hoveredCustomHitZone: previewSession?.hoveredCustomHitZone ?? '',
    focusedCustomHitZones: Array.isArray(previewSession?.focusedCustomHitZones) ? previewSession.focusedCustomHitZones : [],
    domFocusCustomHitZone: previewSession?.domFocusCustomHitZone ?? '',
    hover: previewSession?.hover === true,
    pressed: previewSession?.pressed === true,
    focused: previewSession?.focused === true,
    dragging: previewSession?.dragging === true,
    disabled: previewSession?.disabled === true || core?.enabled === false,
    checked: previewSession?.checked === true,
    selectionActive: false,
    mixed: previewSession?.mixed === true,
    pending: previewSession?.pending === true,
    executed: previewSession?.executed === true,
    animationsEnabled: previewSession?.animationsEnabled !== false,
    reducedMotion: previewSession?.reducedMotion === true,
    highContrast: previewSession?.highContrast === true,
  };
}

export function resolveInteractionContext(control, previewSession = {}) {
  const core = getNodeChild(control, 'Core');
  const behavior = getNodeChild(control, 'Behavior');
  // Cascading selectors: reduce the choices to those visible under the parent
  // selector's current value (a no-op for independent controls).
  const valueRows = visibleChoiceRows(getValueRows(control), previewSession?.dependsParentValue, dependsOnId(control));
  const defaultRow = findDefaultRow(valueRows);
  const buttonType = String(behavior?.buttonType ?? '');
  const valueType = String(behavior?.valueType ?? 'none');
  const defaultValue = behavior?.defaultValue;
  const enumValues = normalizeEnumValues(behavior?.enumValues ?? []);

  if (isSliderBehavior(behavior)) {
    return resolveSliderInteractionContext(control, previewSession);
  }

  if (String(core?.controlType ?? '') === 'CustomComponent') {
    return resolveCustomComponentInteractionContext(control, previewSession);
  }

  let valueRaw = previewSession?.valueOverrideEnabled
    ? previewSession?.valueOverride
    : defaultValue;

  if (valueType === 'bool' && previewSession?.valueOverrideEnabled !== true) {
    valueRaw = previewSession?.checked === true;
  }

  if (buttonType === 'toggle') {
    const checked = typeof previewSession?.checked === 'boolean' ? previewSession.checked : behavior?.defaultValue === true;
    const toggleRow = checked
      ? (valueRows[1] ?? valueRows.find((row) => row?.internalValue === true) ?? null)
      : (valueRows[0] ?? valueRows.find((row) => row?.internalValue === false) ?? null);
    valueRaw = checked;
    return {
      family: String(behavior?.family ?? 'select'),
      role: String(behavior?.role ?? core?.controlType ?? 'toggle'),
      valueType,
      valueRaw,
      valueDisplay: String(toggleRow?.displayText ?? (checked ? 'On' : 'Off')),
      valueEnum: '',
      valueNormalized: checked ? 1 : 0,
      hover: previewSession?.hover === true,
      pressed: previewSession?.pressed === true,
      focused: previewSession?.focused === true,
      dragging: previewSession?.dragging === true,
      disabled: previewSession?.disabled === true || core?.enabled === false,
      checked,
      selectionActive: checked,
      mixed: previewSession?.mixed === true,
      pending: previewSession?.pending === true,
      executed: previewSession?.executed === true,
      animationsEnabled: previewSession?.animationsEnabled !== false,
    };
  }

  if (buttonType === 'radio' || buttonType === 'cyclic' || buttonType === 'combobox' || buttonType === 'listbox') {
    const multi = buttonType === 'radio' && behavior?.selectionMode === 'multi';
    const emptyRadio = buttonType === 'radio' && previewSession?.valueOverrideEnabled === true
      && (valueRaw === '' || (Array.isArray(valueRaw) && valueRaw.length === 0));
    const selectedKeys = multi ? (previewSession?.valueOverrideEnabled === true
      ? (Array.isArray(valueRaw) ? valueRaw : [valueRaw])
      : [...selectedChoiceKeys(valueRows, behavior)]) : null;
    const selectedRows = multi ? valueRows.filter(row => selectedKeys.map(String).includes(String(row.internalValue ?? row.id))) : [];
    const resolvedRow = emptyRadio ? null : multi ? selectedRows[0]
      : findRowByInternalValue(valueRows, valueRaw) ?? findDefaultRow(valueRows);
    const selectionActive = multi ? selectedRows.length > 0 : resolvedRow != null;
    valueRaw = multi ? selectedRows.map(row => row.internalValue ?? row.id) : emptyRadio ? '' : resolvedRow?.internalValue ?? resolvedRow?.id ?? defaultValue ?? '';
    const rowIndex = Math.max(0, valueRows.findIndex((row) => row?.id === resolvedRow?.id));
    const normalizedRow = valueRows.length > 1 ? rowIndex / (valueRows.length - 1) : (resolvedRow ? 1 : 0);
    return {
      family: String(behavior?.family ?? 'select'),
      role: String(behavior?.role ?? core?.controlType ?? 'button'),
      valueType,
      valueRaw,
      valueDisplay: multi ? selectedRows.map(row => row.displayText ?? row.internalValue ?? row.id).join(', ') : String(resolvedRow?.displayText ?? valueRaw ?? ''),
      valueEnum: String(valueRaw ?? ''),
      valueNormalized: clamp(normalizedRow, 0, 1),
      hover: previewSession?.hover === true,
      pressed: previewSession?.pressed === true,
      focused: previewSession?.focused === true,
      dragging: previewSession?.dragging === true,
      disabled: previewSession?.disabled === true || core?.enabled === false,
      checked: buttonType === 'radio' || buttonType === 'combobox' ? false : previewSession?.checked === true,
      selectionActive,
      mixed: previewSession?.mixed === true,
      pending: previewSession?.pending === true,
      executed: previewSession?.executed === true,
      animationsEnabled: previewSession?.animationsEnabled !== false,
    };
  }

  if (valueType === 'enum') {
    valueRaw = resolveEnumDefaultValue(enumValues, valueRaw);
  } else if (String(behavior?.family ?? '') === 'range') {
    valueRaw = getCurrentRangeValue(behavior, previewSession);
  }

  const min = getRangeMin(behavior);
  const max = getRangeMax(behavior);
  const normalizedSource = isNumeric(valueRaw) ? valueRaw : (valueRaw === true ? max : min);
  const valueNormalized = valueType === 'enum'
    ? clamp(getEnumNormalizedValue(enumValues, valueRaw), 0, 1)
    : clamp(normalizeRange(snapRangeValue(behavior, normalizedSource), min, max), 0, 1);
  const valueDisplay = String(behavior?.family === 'range'
    ? resolveRangeDisplayValue(behavior, previewSession)
    : (valueType === 'enum' ? String(valueRaw ?? '') : String(valueRaw ?? '')));

  // Two-value (min/max) range spinner carries a low (start) and high (end)
  // value plus which one is active. These extra signals feed the low/high text
  // bindings and the active-field highlight state; single-value ranges (Number)
  // leave them undefined and are unaffected.
  let twoValueSignals = {};
  if (isTwoValueRange(behavior)) {
    const startValue = getRangeStartValue(behavior, previewSession);
    const endValue = getRangeEndValue(behavior, previewSession);
    twoValueSignals = {
      startValueRaw: startValue,
      endValueRaw: endValue,
      startValueDisplay: formatRangeValue(behavior, startValue),
      endValueDisplay: formatRangeValue(behavior, endValue),
      startValueNormalized: clamp(normalizeRange(startValue, min, max), 0, 1),
      endValueNormalized: clamp(normalizeRange(endValue, min, max), 0, 1),
      activeHandle: getRangeActiveHandle(previewSession),
    };
  }

  return {
    family: String(behavior?.family ?? 'trigger'),
    role: String(behavior?.role ?? core?.controlType ?? 'custom'),
    valueType,
    valueRaw,
    valueDisplay,
    valueEnum: valueType === 'enum' ? String(valueRaw ?? '') : '',
    valueNormalized,
    ...twoValueSignals,
    hover: previewSession?.hover === true,
    pressed: previewSession?.pressed === true,
    focused: previewSession?.focused === true,
    dragging: previewSession?.dragging === true,
    disabled: previewSession?.disabled === true || core?.enabled === false,
    checked: previewSession?.checked === true || valueRaw === true,
    selectionActive: false,
    mixed: previewSession?.mixed === true,
    pending: previewSession?.pending === true,
    executed: previewSession?.executed === true,
    animationsEnabled: previewSession?.animationsEnabled !== false,
  };
}

// Apply a CustomComponent's bindings to a (already cloned/materialized) control
// in place, given the current interaction signals. Each binding reads its source
// channel/state from `signals` and writes the mapped result to its target
// property path. This is the live recompute seam: callers re-run it whenever the
// signals change (the runtime does so reactively via resolveInteractiveControl;
// the Test Bench calls it on its preview snapshot) so bindings track value
// changes instead of being frozen at materialize time. Returns the same control.
export function applyCustomBindings(control, signals = {}) {
  const bindings = getNodeChild(control, 'Bindings');
  if (!bindings || bindings.enabled === false) return control;
  for (const binding of Object.values(bindings?._children ?? {})) {
    if (!binding || binding.enabled === false) continue;
    const sourceValue = bindingSourceValue(binding, signals);
    const resolvedValue = resolveBindingValue(binding, sourceValue);
    if (resolvedValue === undefined) continue;
    setTreeValueAtPath(control, binding.target, binding.add === true
      ? addedBindingValue(treeValueAtPath(control, binding.target), resolvedValue)
      : resolvedValue);
  }
  return control;
}

/**
 * A binding that adds (`add`): its result added to the property as the bindings before it left it,
 * or as the layer has it. One property moved by two values: a range's fill as long as its end less
 * its start, a sweep from one handle to the other, a readout that is the start, a dash and the end.
 * Numbers add; text is joined.
 */
export function addedBindingValue(previous, value) {
  if (typeof value === 'string' || typeof previous === 'string') return `${previous ?? ''}${value}`;
  return numberOr(previous, 0) + numberOr(value, 0);
}

// A drawing shared across controls has the same keys in the same order on every visit.
// Only remember frozen sources. The resolved copy and mutable sections can gain keys.
const frozenKeys = new WeakMap();
function sourceKeysOf(source) {
  let keys = frozenKeys.get(source);
  if (!keys) {
    keys = Object.keys(source);
    if (Object.isFrozen(source)) frozenKeys.set(source, keys);
  }
  return keys;
}

/**
 * `resolved`, with every part of it that came out equal to the part of `source` it was copied from
 * put back as that part, where `source`'s is frozen (one object that controls share; see
 * stores/documentShape.js). Returns `[value, equal]` for the subtree. Only `resolved`'s own objects
 * are written to, and only once their subtree has been compared.
 *
 * WHY. Resolving copies the whole control, so the variants, bindings and states can be written into
 * it, and a custom component is mostly parts no state or binding touches. The copy was kept for as
 * long as the control was drawn: 296 KB for each of GAIA's 184 custom components, every one a copy
 * of drawings the controls otherwise share, 54 MB of a player page's 200.
 */
function reshareUnchanged(resolved, source) {
  if (resolved === source) return [resolved, true];
  if (resolved === null || source === null || typeof resolved !== 'object' || typeof source !== 'object') {
    return [resolved, Object.is(resolved, source)];
  }
  if (Array.isArray(resolved) !== Array.isArray(source)) return [resolved, false];
  const keys = Object.keys(resolved);
  const sourceKeys = sourceKeysOf(source);
  let equal = keys.length === sourceKeys.length;
  for (let i = 0; i < keys.length; i++) {
    const key = keys[i];
    // Matching keys are already known to be own properties. Keep looking for shared
    // descendants even after a difference, including when a patch reordered the keys.
    if (sourceKeys[i] !== key) {
      equal = false;
      if (!Object.hasOwn(source, key)) continue;
    }
    const current = resolved[key];
    const original = source[key];
    // Most drawing properties are unchanged numbers and strings. Avoid a recursive
    // call and a result pair for each of them.
    if (current === original) continue;
    const [value, same] = reshareUnchanged(current, original);
    if (value !== current) resolved[key] = value;
    if (!same) equal = false;
  }
  return equal && Object.isFrozen(source) ? [source, true] : [resolved, equal];
}

/**
 * The control as drawn: its variant, generators, bindings, states and keyframes applied, and the
 * interaction runtime they were worked out from.
 *
 * `shareUnchanged` (the canvas, CanvasControl) keeps only what the resolution changed: everything
 * else is the control's own shared, frozen objects again (reshareUnchanged). The result is then
 * read-only in those places, which every other caller here would not expect, so it is opt-in.
 */
export function resolveInteractiveControl(control, previewSession = {}, { shareUnchanged = false } = {}) {
  const behavior = getNodeChild(control, 'Behavior');
  const parts = getNodeChild(control, 'Parts');
  const bindings = getNodeChild(control, 'Bindings');
  const states = getNodeChild(control, 'States');
  const animations = getNodeChild(control, 'Animations');
  const isCustomComponent = String(getNodeChild(control, 'Core')?.controlType ?? '') === 'CustomComponent';
  const effectivePreviewSession = isCustomComponent
    ? { ...(previewSession ?? {}), pressed: false }
    : previewSession;
  // Quiet states (every type starts with Hover and the like, 2026-12-08: utils/quietStates.js) lay
  // nothing on the control, so they do not cost it the copy below. A Meter written four times a
  // second on a panel of hundreds would otherwise be copied whole on every write for a Hover that
  // draws nothing. A state that changes something still takes the full path.
  const hasInteractiveSections = !!behavior
    || Object.keys(parts?._children ?? {}).length > 0
    || Object.keys(bindings?._children ?? {}).length > 0
    || statesChangeSomething(states)
    || Object.keys(animations?._children ?? {}).length > 0;

  if (!hasInteractiveSections) {
    const signals = resolveInteractionContext(control, effectivePreviewSession);
    const runtime = createEmptyRuntime(signals);
    // Still reported, for what reads them: the Animation tab's state chips, the Preview inspector.
    if (states?.enabled !== false && hasStates(states)) {
      runtime.activeStates = statesInPrecedence(states)
        .filter(([, state]) => evaluateState(state, signals))
        .map(([name]) => name);
    }
    return { control, runtime };
  }

  const resolved = deepClone(control);
  // A keyframe track on a value channel (`ValueChannels.<name>`, utils/keyframeModel.js) is a
  // value, not a look: it goes into the session's custom values so the signals, and everything
  // bindings and generators draw from them (a filmstrip's frame, a meter's bar), follow it.
  const { channelOverrides, lookOverlay } = splitKeyframeOverlay(effectivePreviewSession?.keyframeOverlay);
  const signalSession = channelOverrides
    ? { ...(effectivePreviewSession ?? {}), customValues: { ...(effectivePreviewSession?.customValues ?? {}), ...channelOverrides } }
    : effectivePreviewSession;
  const signals = resolveInteractionContext(control, signalSession);
  // The copy's chosen variant is its base look: applied first, so bindings and states still act
  // on top of it. Patches on a part a generator makes are retried once the generators have run.
  const variantPending = isCustomComponent ? applyActiveVariant(resolved) : null;
  materializeCustomComponent(resolved, signals);
  if (variantPending) applyVariantPatches(resolved, variantPending);
  applyCustomBindings(resolved, signals);
  const resolvedStates = getNodeChild(resolved, 'States');

  const activeStates = resolvedStates?.enabled === false
    ? []
    : statesInPrecedence(resolvedStates).filter(([, state]) => evaluateState(state, signals));

  // A choice group's hover, press, focus and choice belong to its options, each drawn with the
  // states it is in (choiceGroupStyle.js): laid on the whole control they painted every option and
  // the frame alike. They are still reported active, for animations keyed to a state.
  const choiceGroup = isRadioGroupControl(resolved);
  for (const [, state] of activeStates) {
    if (choiceGroup && isOptionState(state)) continue;
    applyStatePatches(resolved, state);
  }

  // A running keyframe animation, or the Animation tab's playhead: a path → value map written by
  // utils/keyframePlayer.js into stores/keyframeOverlays.js and handed in with the session. It
  // lands after the states, where a state's own patch would, and before scaling, like one.
  if (lookOverlay) {
    applyPatchMap(resolved, lookOverlay);
  }

  // Resize policy: with Transform.contentScaleMode === 'scaleInternals',
  // px-unit internals (parts, zones) scale to the instance size relative to
  // the stamped design size. Applied last so materialization, bindings, and
  // state patches all keep authoring in design space.
  if (isCustomComponent) applyCustomInternalScale (resolved);

  // Combined shapes (utils/booleanGroups.js) take their operands as they are NOW — after variants,
  // generators, bindings, states and scaling — so a binding that moves a hole moves it in the shape.
  if (isCustomComponent) attachBooleanInputs(getNodeChild(resolved, 'Parts')?._children);

  const transitions = buildTransitionCatalog(resolved, effectivePreviewSession);
  const keyframes = buildKeyframeCatalog(resolved, effectivePreviewSession);

  return {
    control: shareUnchanged ? reshareUnchanged(resolved, control)[0] : resolved,
    runtime: {
      signals,
      activeStates: activeStates.map(([name]) => name),
      transitions,
      keyframes,
    },
  };
}
