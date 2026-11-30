/**
 * turingPresets.js — the Turing machine's built-in presets: the Components showcase's twenty-first part
 * (docs/design/component-presets.md, The Turing machine), after the Macro, in the library under Turing
 * machine.
 *
 *   Phase 1, what plays today: Attention, the whole machine.
 *   Phase 2, drawn from its head, its chance and its gate (utils/turingMotion.js): Step, Chance, Gate, and
 *   Demo (the register drawn or evolving by itself in Preview).
 *
 * Refused with the reason where the machine cannot show one (animationPresetModel.js, turingRefuses):
 * what plays as the head steps wants a clock that runs; what plays as a step changes wants a loop that
 * may change (or the Drift demo); the gate's light and ring want the gate shown.
 *
 * Ids `ce:turing:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo draws the register, never the one its ports send.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const TURING_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole machine' },
  { id: 'step', label: 'Step', note: 'the head walking the register' },
  { id: 'chance', label: 'Chance', note: 'what changes, and how locked the loop is' },
  { id: 'gate', label: 'Gate', note: 'the gate as a step opens it' },
  { id: 'demo', label: 'Demo', note: 'the register drawn by itself in Preview: never sent; a hand takes over' },
]);

const TURING = 'Turing';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Turing.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: TURING,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: TURING,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "listen to this one"', type: TURING,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: TURING,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: TURING,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const STEP = [
  { id: 'head-glow', name: 'Head glow', how: 'each step', what: 'a glow round the step playing', type: TURING, ...set({ headGlow: true }) },
  { id: 'step-flash', name: 'Step flash', how: 'each step', what: 'each step flashes as the head reaches it', type: TURING, ...set({ stepFlash: true }) },
  { id: 'trail', name: 'Trail', how: 'each step', what: 'the steps just played lit behind the head', type: TURING, ...set({ headTrail: true }) },
  { id: 'value-thrown', name: 'Value thrown', how: 'each step', what: 'each step\'s value thrown up as it plays', type: TURING, ...set({ valueThrown: true }) },
];

const CHANCE = [
  { id: 'change-flash', name: 'Change flash', how: 'by chance', what: 'a step that changes as it plays flashes', type: TURING, ...set({ changeFlash: true }) },
  { id: 'ghost', name: 'Ghost', how: 'by chance', what: 'a changed step\'s old height left, fading', type: TURING, ...set({ changeGhost: true }) },
  { id: 'lock', name: 'Lock', how: 'always', what: 'a padlock and meter: how locked the loop is', type: TURING, ...set({ lockMeter: true }) },
  { id: 'loop-seam', name: 'Loop seam', how: 'each lap', what: 'the field flashes as the head comes round', type: TURING, ...set({ loopSeam: true }) },
];

const GATE = [
  { id: 'gate-flash', name: 'Gate flash', how: 'gate opens', what: 'the gate\'s light flashes as a step opens it', type: TURING, ...set({ gateFlash: true }) },
  { id: 'threshold', name: 'Threshold', how: 'always', what: 'the gate\'s threshold drawn across the bars', type: TURING, ...set({ thresholdLine: true }) },
  { id: 'gate-ring', name: 'Gate ring', how: 'gate opens', what: 'a ring from the gate as it opens', type: TURING, ...set({ gateRing: true }) },
];

const DEMO = [
  { id: 'seed', name: 'Seed', how: 'in Preview', what: 'a hand draws a new shape across the steps', type: TURING, ...set({ demo: 'seed' }) },
  { id: 'drift', name: 'Drift', how: 'in Preview', what: 'it evolves, locked to wild and back; never sent', type: TURING, ...set({ demo: 'drift' }) },
];

export const TURING_PRESETS = buildComponentPresets({
  component: 'Turing machine',
  prefix: 'turing',
  groups: TURING_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, step: STEP, chance: CHANCE, gate: GATE, demo: DEMO },
});
