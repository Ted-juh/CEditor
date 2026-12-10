/**
 * numpadPresets.js — the Numpad's built-in presets: the Components showcase's thirty-third part
 * (docs/design/component-presets.md, The Numpad), after the Constraint, in the library under Numpad.
 *
 *   Phase 1, what plays today: Attention, the whole pad.
 *   Phase 2, drawn from its keys and its readout (utils/numpadMotion.js): Keys, Display, and Demo (typing by
 *   itself in Preview).
 *
 * Refused with the reason where the pad cannot show one (animationPresetModel.js, numpadRefuses): what plays
 * as keys are pressed wants presses (Editable, or a Demo); what is drawn in the readout wants it shown; the
 * roll wants the committed value shown after Enter.
 *
 * Ids `ce:numpad:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo's typing is drawn, never committed.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const NUMPAD_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole pad' },
  { id: 'keys', label: 'Keys', note: 'each key as it is pressed' },
  { id: 'display', label: 'Display', note: 'the readout as a value is typed and committed' },
  { id: 'demo', label: 'Demo', note: 'typing by itself in Preview: never sent; a key pressed takes over' },
]);

const NUMPAD = 'Numpad';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Numpad.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: NUMPAD,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: NUMPAD,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "type the patch here"', type: NUMPAD,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: NUMPAD,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: NUMPAD,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const KEYS = [
  { id: 'press-flash', name: 'Press flash', how: 'a key pressed', what: 'the key flashing as it is pressed', type: NUMPAD, ...set({ pressFlash: true }) },
  { id: 'ripple', name: 'Ripple', how: 'a key pressed', what: 'a ring spreading from the key pressed', type: NUMPAD, ...set({ keyRipple: true }) },
  { id: 'digit-flight', name: 'Digit flight', how: 'a digit typed', what: 'the digit flying up to the readout', type: NUMPAD, ...set({ digitFlight: true }) },
];

const DISPLAY = [
  { id: 'cursor', name: 'Cursor', how: 'while typing', what: 'a cursor blinking after the entry', type: NUMPAD, ...set({ cursor: true }) },
  { id: 'commit-flash', name: 'Commit flash', how: 'Enter', what: 'the readout flashing on Enter, shaking if refused', type: NUMPAD, ...set({ commitFlash: true }) },
  { id: 'roll', name: 'Roll', how: 'Enter', what: 'the value committed rolling in, digit by digit', type: NUMPAD, ...set({ valueRoll: true }) },
  { id: 'range', name: 'Range', how: 'always', what: 'a bar of where the value sits in its range', type: NUMPAD, ...set({ rangeBar: true }) },
];

const DEMO = [
  { id: 'type', name: 'Type', how: 'in Preview', what: 'a hand types values and Enter; never sent', type: NUMPAD, ...set({ demo: 'type' }) },
  { id: 'mistype', name: 'Mistype', how: 'in Preview', what: 'one out of range, refused, cleared, retyped', type: NUMPAD, ...set({ demo: 'mistype' }) },
];

export const NUMPAD_PRESETS = buildComponentPresets({
  component: 'Numpad',
  prefix: 'numpad',
  groups: NUMPAD_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, keys: KEYS, display: DISPLAY, demo: DEMO },
});
