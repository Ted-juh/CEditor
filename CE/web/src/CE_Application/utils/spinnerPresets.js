/**
 * spinnerPresets.js — the Number's and the Range's built-in presets: the Components showcase's fortieth
 * and forty-first parts (docs/design/component-presets.md, The Number and the Range), after the Text input,
 * in the library under Number and Range.
 *
 * Both are spinners: a field of numbers between a − and a + (a Range two fields, low and high). So:
 *
 *   Phase 1, what plays today: Attention, the whole spinner.
 *   Phase 2, drawn, their own (utils/spinnerMotion.js): Count (the field flashing, the old number floating
 *   away, an edge glowing, as the value changes: drawn round the field, since in Preview it is a native
 *   field the text engine cannot cut), Step (the stepper flashing, the change thrown, a bar) and Demo
 *   (Count, Wander: the value moved in Preview, drawn, never sent).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, spinnerRefuses): a Demo or the
 * bar on a spinner with no room between Min and Max.
 *
 * Ids `ce:number:<name>` and `ce:range:<name>`, applied linked and carried by the panel as any other. All
 * but Attention are settings of the Spinner section. Nothing in any of them is sent: a step a hand makes is.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

const groupsFor = (what) => Object.freeze([
  { id: 'attention', label: 'Attention', note: `motion that calls the eye to the whole ${what}` },
  { id: 'count', label: 'Count', note: 'the numbers as the value changes' },
  { id: 'step', label: 'Step', note: 'a step taken, and where the value sits' },
  { id: 'demo', label: 'Demo', note: 'the value moved in Preview: never sent; a hand takes over' },
]);

const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Spinner.${key}`, value])));

function catalogue(type, what) {
  return {
    attention: [
      { id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type,
        animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.05 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) } },
      { id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type,
        animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) } },
      { id: 'look-here', name: 'Look here', how: 'a script plays it', what: `jumps, as a panel says "set this ${what}"`, type,
        animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) } },
      { id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type,
        animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) } },
      { id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type,
        animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.05 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) } },
    ],
    count: [
      { id: 'field-flash', name: 'Field flash', how: 'value changes', what: 'the field flashes as the value changes', type, ...set({ fieldFlash: true }) },
      { id: 'old-value', name: 'Old value', how: 'value changes', what: 'the old number floats away the way it went', type, ...set({ oldValue: true }) },
      { id: 'edge-glow', name: 'Edge glow', how: 'value changes', what: 'the field\'s edge glows on the side it went', type, ...set({ riseGlow: true }) },
    ],
    step: [
      { id: 'step-flash', name: 'Step flash', how: 'a step', what: 'the − or + it went by flashes', type, ...set({ stepFlash: true }) },
      { id: 'throw', name: 'Throw', how: 'a step', what: 'the change thrown up from the field, +1', type, ...set({ deltaThrown: true }) },
      { id: 'bar', name: 'Bar', how: 'always', what: what === 'range' ? 'a bar along the foot from low to high' : 'a bar along the foot, filled to the value', type, ...set({ rangeBar: true }) },
    ],
    demo: [
      { id: 'count', name: 'Count', how: 'in Preview', what: what === 'range' ? 'the ends spread a few steps and close' : 'counted a few steps up and back down', type, ...set({ demo: 'count' }) },
      { id: 'wander', name: 'Wander', how: 'in Preview', what: what === 'range' ? 'each end wandering a step or three' : 'wandering a step or three either way', type, ...set({ demo: 'wander' }) },
    ],
  };
}

export const NUMBER_PRESET_GROUPS = groupsFor('number');
export const NUMBER_PRESETS = buildComponentPresets({
  component: 'Number', prefix: 'number', groups: NUMBER_PRESET_GROUPS, byGroup: catalogue('Number', 'number'),
});
export const RANGE_PRESET_GROUPS = groupsFor('range');
export const RANGE_PRESETS = buildComponentPresets({
  component: 'Range', prefix: 'range', groups: RANGE_PRESET_GROUPS, byGroup: catalogue('Range', 'range'),
});
