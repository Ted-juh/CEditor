/**
 * stripPresets.js — the touch strip's built-in presets: the Components showcase's thirty-fifth part
 * (docs/design/component-presets.md, The Touch strip), after the Panic, in the library under Touch strip.
 *
 * The plain touch strip is the Ribbon control in its flat style, the one the pitch and mod wheels are in
 * theirs (utils/wheelPresets.js). What a finger does on it is its own: it lands at a place. So:
 *
 *   Phase 1, what plays today: Attention, the whole strip.
 *   Phase 2: Touch (its own: rings where a finger lands, its trail, a glow under it), Light and Readout
 *   (the wheels' settings that fit a strip), and Demo (Tap, its own: a finger landing at one place after
 *   another; and the wheels' Sweep).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, wheelRefuses): what plays where
 * a finger lands is refused on a wheel, which is turned, not touched at a place.
 *
 * Ids `ce:strip:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings of the Ribbon section. Nothing in any of them is sent: the Demo moves the strip drawn.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const STRIP_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole strip' },
  { id: 'touch', label: 'Touch', note: 'a finger on the strip: where it lands and where it slides' },
  { id: 'light', label: 'Light', note: 'light that shows the value' },
  { id: 'readout', label: 'Readout', note: 'its value, in words' },
  { id: 'demo', label: 'Demo', note: 'a finger drawn in Preview: never sent; a real one takes over' },
]);

const STRIP = 'Ribbon';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Ribbon.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: STRIP,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: STRIP,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "slide here"', type: STRIP,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: STRIP,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: STRIP,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const TOUCH = [
  { id: 'touch-rings', name: 'Touch rings', how: 'a finger lands', what: 'rings spreading from where a finger lands', type: STRIP, ...set({ touchRings: true }) },
  { id: 'trail', name: 'Trail', how: 'as it slides', what: 'the finger\'s trail as it slides, fading', type: STRIP, ...set({ fingerTrail: true }) },
  { id: 'glow', name: 'Glow', how: 'under a finger', what: 'a glow under the finger while it touches', type: STRIP, ...set({ touchGlow: true }) },
];

const LIGHT = [
  { id: 'bend-light', name: 'Bend light', how: 'as it moves', what: 'the strip lit the further it is from rest', type: STRIP, ...set({ bendLight: true }) },
  { id: 'fill-rail', name: 'Fill rail', how: 'as it moves', what: 'a light beside it, filled to the value', type: STRIP, ...set({ fillRail: true }) },
  { id: 'led-ladder', name: 'LED ladder', how: 'as it moves', what: 'a row of LEDs beside it, lit to the value', type: STRIP, ...set({ ledLadder: true }) },
];

const READOUT = [
  { id: 'midi-value', name: 'MIDI value', how: 'as it moves', what: 'the value as MIDI says it, 0 to 127', type: STRIP, ...set({ showValue: true, readoutUnit: 'midi' }) },
  { id: 'values-thrown', name: 'Values thrown', how: 'let go', what: 'the value thrown up as the finger lifts', type: STRIP, ...set({ throwValues: true }) },
];

const DEMO = [
  { id: 'tap', name: 'Tap', how: 'in Preview', what: 'a finger lands at one place after another', type: STRIP, ...set({ demo: 'tap' }) },
  { id: 'sweep', name: 'Sweep', how: 'in Preview', what: 'a finger slides all the way up and back', type: STRIP, ...set({ demo: 'sweep' }) },
];

export const STRIP_PRESETS = buildComponentPresets({
  component: 'Touch strip',
  prefix: 'strip',
  groups: STRIP_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, touch: TOUCH, light: LIGHT, readout: READOUT, demo: DEMO },
});
