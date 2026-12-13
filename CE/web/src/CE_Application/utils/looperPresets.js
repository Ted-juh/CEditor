/**
 * looperPresets.js — the Gesture Looper's built-in presets: the Components showcase's nineteenth part
 * (docs/design/component-presets.md, The Looper), after the Matrix, in the library under Looper.
 *
 *   Phase 1, what plays today: Attention, the whole looper.
 *   Phase 2, drawn from its loop, its takes and the hand that records them (utils/looperMotion.js): Loop,
 *   Curve, Record, and Demo (takes drawn by themselves in Preview).
 *
 * Refused with the reason where the looper cannot show one (animationPresetModel.js, looperRefuses):
 * what plays as the loop goes round wants a loop that runs; the trail wants the playhead it follows; what
 * plays under the hand wants a hand that may record.
 *
 * Ids `ce:looper:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo draws takes, never the lanes its ports send.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const LOOPER_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole looper' },
  { id: 'loop', label: 'Loop', note: 'the loop going round' },
  { id: 'curve', label: 'Curve', note: 'each take as it plays, and what it sends' },
  { id: 'record', label: 'Record', note: 'a take as it is drawn, and as it replaces the last' },
  { id: 'demo', label: 'Demo', note: 'takes drawn by themselves in Preview: never stored, never sent; a hand takes over' },
]);

const LOOPER = 'Looper';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Looper.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: LOOPER,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: LOOPER,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "record one here"', type: LOOPER,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: LOOPER,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: LOOPER,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const LOOP = [
  { id: 'lap-flash', name: 'Lap flash', how: 'each lap', what: 'the lanes flash as the loop comes round', type: LOOPER, ...set({ lapFlash: true }) },
  { id: 'trail', name: 'Trail', how: 'as it plays', what: 'a wash behind the playhead, fading', type: LOOPER, ...set({ playheadTrail: true }) },
  { id: 'played-lit', name: 'Played lit', how: 'as it plays', what: 'the part of each take played this lap, lit', type: LOOPER, ...set({ playedLit: true }) },
  { id: 'lap-lamps', name: 'Lap lamps', how: 'each lap', what: 'four lamps along the foot count the laps', type: LOOPER, ...set({ lapLamps: true }) },
];

const CURVE = [
  { id: 'bead-glow', name: 'Bead glow', how: 'as it plays', what: 'the dot on each take glows as high as it is', type: LOOPER, ...set({ beadGlow: true }) },
  { id: 'readout', name: 'Readout', how: 'as it plays', what: 'each lane\'s value at the playhead, as a number', type: LOOPER, ...set({ readout: true }) },
  { id: 'peaks', name: 'Peaks', how: 'as it plays', what: 'a spark where a take turns, as the playhead passes', type: LOOPER, ...set({ peakSpark: true }) },
  { id: 'level', name: 'Level', how: 'as it plays', what: 'a level at each lane\'s end: what it sends', type: LOOPER, ...set({ level: true }) },
];

const RECORD = [
  { id: 'rec-glow', name: 'Rec glow', how: 'while recording', what: 'the lane being recorded rimmed in red', type: LOOPER, ...set({ recGlow: true }) },
  { id: 'pen', name: 'Pen', how: 'while recording', what: 'the pen\'s tip and its last stroke, glowing', type: LOOPER, ...set({ penTrail: true }) },
  { id: 'take-swap', name: 'Take swap', how: 'let go', what: 'the old take fades as the new one settles', type: LOOPER, ...set({ takeSwap: true }) },
];

const DEMO = [
  { id: 'draw', name: 'Draw', how: 'in Preview', what: 'takes drawn a lane at a time; never in a plug-in', type: LOOPER, ...set({ demo: 'draw' }) },
  { id: 'shapes', name: 'Shapes', how: 'in Preview', what: 'each take turns into the next shape; never sent', type: LOOPER, ...set({ demo: 'shapes' }) },
];

export const LOOPER_PRESETS = buildComponentPresets({
  component: 'Looper',
  prefix: 'looper',
  groups: LOOPER_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, loop: LOOP, curve: CURVE, record: RECORD, demo: DEMO },
});
