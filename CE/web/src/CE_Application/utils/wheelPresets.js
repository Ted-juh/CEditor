/**
 * wheelPresets.js — the pitch and mod wheels' built-in presets: the Components showcase's twelfth
 * part (docs/design/component-presets.md, The pitch and mod wheels), after the Step Sequencer, in the
 * library under Pitch and mod wheels.
 *
 *   Phase 1, what plays today: Attention, the whole wheel.
 *   Phase 2, drawn from what the wheel is doing (utils/wheelMotion.js): Wheel (the wheel itself),
 *   Light, Readout, Trace, and Demo (it moves by itself in Preview).
 *
 * They read the Ribbon section, which the pitch wheel, the mod wheel and the plain touch strip share,
 * so they play on the strip too where they fit, and are refused with the reason where they do not
 * (animationPresetModel.js, wheelRefuses). `type` is the wheel the showcase puts each on first.
 *
 * Ids `ce:wheel:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings: how the wheel draws, not an animation laid over it. Nothing in any of them is sent: the
 * Demo moves the drawn wheel, never the value its ports send.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const WHEEL_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole wheel' },
  { id: 'wheel', label: 'Wheel', note: 'the wheel itself, under the hand and at rest' },
  { id: 'light', label: 'Light', note: 'light that shows how far it is moved' },
  { id: 'readout', label: 'Readout', note: 'its value, in the words a player uses' },
  { id: 'trace', label: 'Trace', note: 'where it is against where it rests, and where it was' },
  { id: 'demo', label: 'Demo', note: 'it moves by itself in Preview: drawn, never sent; a hand takes over' },
]);

const PITCH = 'PitchWheel';
const MOD = 'ModWheel';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Ribbon.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: PITCH,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.05 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: PITCH,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "bend this"', type: PITCH,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: PITCH,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.06, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: PITCH,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.06 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const WHEEL = [
  { id: 'rolling-ridges', name: 'Rolling ridges', how: 'as it moves', what: 'its surface turns as it moves, as a real wheel\'s does', type: MOD, ...set({ rollRidges: true }) },
  { id: 'settle', name: 'Settle', how: 'let go', what: 'the wheel shudders as it snaps back to rest', type: PITCH, ...set({ settle: true }) },
  { id: 'lift', name: 'Lift', how: 'under the hand', what: 'the wheel rises a little while it is held', type: MOD, ...set({ lift: true }) },
  { id: 'detent-tick', name: 'Detent tick', how: 'passing rest', what: 'a tick of light as it passes the centre', type: PITCH, ...set({ detentTick: true }) },
];

const LIGHT = [
  { id: 'bend-light', name: 'Bend light', how: 'as it moves', what: 'the wheel lights the further it is moved from rest', type: PITCH, ...set({ bendLight: true }) },
  { id: 'fill-rail', name: 'Fill rail', how: 'as it moves', what: 'a light in the slot beside it, filled to the value', type: MOD, ...set({ fillRail: true }) },
  { id: 'centre-lamp', name: 'Centre lamp', how: 'at rest', what: 'a lamp at the centre, lit while the wheel rests there', type: PITCH, ...set({ centreLamp: true }) },
  { id: 'led-ladder', name: 'LED ladder', how: 'as it moves', what: 'a column of LEDs lit to the value', type: MOD, ...set({ ledLadder: true }) },
];

const READOUT = [
  { id: 'semitones', name: 'Semitones', how: 'as it moves', what: 'the bend in semitones, over a range of two either way', type: PITCH, ...set({ showValue: true, readoutUnit: 'semitones' }) },
  { id: 'midi-value', name: 'MIDI value', how: 'as it moves', what: 'the value as MIDI says it: 0 to 127, or a bend of ±8192', type: MOD, ...set({ showValue: true, readoutUnit: 'midi' }) },
  { id: 'values-thrown', name: 'Values thrown', how: 'let go', what: 'the value thrown up as the hand lets go', type: MOD, ...set({ throwValues: true }) },
];

const TRACE = [
  { id: 'bend-arc', name: 'Bend arc', how: 'as it moves', what: 'an arc beside it from rest to where it is', type: PITCH, ...set({ bendArc: true }) },
  { id: 'echo', name: 'Echo', how: 'as it moves', what: 'ghosts of the notch where it just was', type: MOD, ...set({ echo: true }) },
  { id: 'ticks', name: 'Ticks', how: 'as it moves', what: 'marks along the slot, a semitone apart, the nearest lit', type: PITCH, ...set({ ticks: true }) },
];

const DEMO = [
  { id: 'vibrato', name: 'Vibrato', how: 'in Preview', what: 'a wobble that swells in and out; never in a plug-in', type: PITCH, ...set({ demo: 'vibrato' }) },
  { id: 'swell', name: 'Swell', how: 'in Preview', what: 'a slow rise and fall; never in a plug-in', type: MOD, ...set({ demo: 'swell' }) },
  { id: 'sweep', name: 'Sweep', how: 'in Preview', what: 'all the way up and back down; never in a plug-in', type: MOD, ...set({ demo: 'sweep' }) },
];

export const WHEEL_PRESETS = buildComponentPresets({
  component: 'Pitch and mod wheels',
  prefix: 'wheel',
  groups: WHEEL_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, wheel: WHEEL, light: LIGHT, readout: READOUT, trace: TRACE, demo: DEMO },
});
