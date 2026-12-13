/**
 * macroPresets.js — the Macro's built-in presets: the Components showcase's twentieth part
 * (docs/design/component-presets.md, The Macro), after the Looper, in the library under Macro.
 *
 *   Phase 1, what plays today: Attention, the whole macro.
 *   Phase 2, drawn from its knob, its lanes and what joins them (utils/macroMotion.js): Knob, Lanes,
 *   Links, and Demo (the knob turned by itself in Preview).
 *
 * Refused with the reason where the macro cannot show one (animationPresetModel.js, macroRefuses): what
 * plays as a hand lets go wants a hand that may turn it; what plays on the lanes wants the lanes shown;
 * the chevrons want a lane that goes the other way.
 *
 * Ids `ce:macro:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo turns the knob drawn, never the one its slots send.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const MACRO_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole macro' },
  { id: 'knob', label: 'Knob', note: 'the turn, round the ring' },
  { id: 'lanes', label: 'Lanes', note: 'each slot as it follows the turn' },
  { id: 'links', label: 'Links', note: 'what joins the knob to its slots' },
  { id: 'demo', label: 'Demo', note: 'the knob turned by itself in Preview: drawn, never sent; a hand takes over' },
]);

const MACRO = 'Macro';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Macro.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: MACRO,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: MACRO,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "turn this one"', type: MACRO,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: MACRO,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: MACRO,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const KNOB = [
  { id: 'ring-glow', name: 'Ring glow', how: 'as it turns', what: 'a glow along the ring, brighter the further round', type: MACRO, ...set({ ringGlow: true }) },
  { id: 'ring-ticks', name: 'Ring ticks', how: 'as it turns', what: 'ticks round the ring, lit as the turn passes', type: MACRO, ...set({ ringTicks: true }) },
  { id: 'trail', name: 'Trail', how: 'as it turns', what: 'a trail behind the pointer, fading', type: MACRO, ...set({ turnTrail: true }) },
  { id: 'value-thrown', name: 'Value thrown', how: 'let go', what: 'the value thrown up as a hand lets go', type: MACRO, ...set({ valueThrown: true }) },
];

const LANES = [
  { id: 'flow', name: 'Flow', how: 'as it turns', what: 'light runs along each lane the way it moves', type: MACRO, ...set({ laneFlow: true }) },
  { id: 'cascade', name: 'Cascade', how: 'as it turns', what: 'each lane follows a moment after the one above', type: MACRO, ...set({ cascade: true }) },
  { id: 'reach', name: 'Reach', how: 'always', what: 'all each lane can reach, drawn faint', type: MACRO, ...set({ reach: true }) },
  { id: 'curve', name: 'Curve', how: 'always', what: 'the curve each lane follows, a dot riding it', type: MACRO, ...set({ curveDot: true }) },
];

const LINKS = [
  { id: 'wires', name: 'Wires', how: 'as it turns', what: 'a wire from the knob to each lane, lit as it moves', type: MACRO, ...set({ wires: true }) },
  { id: 'end-flash', name: 'End flash', how: 'at an end', what: 'a lane flashes as it reaches the end of its reach', type: MACRO, ...set({ endFlash: true }) },
  { id: 'reverse-marks', name: 'Reverse marks', how: 'always', what: 'chevrons run back along a lane going the other way', type: MACRO, ...set({ reverseMarks: true }) },
];

const DEMO = [
  { id: 'sweep', name: 'Sweep', how: 'in Preview', what: 'turned end to end and back; never in a plug-in', type: MACRO, ...set({ demo: 'sweep' }) },
  { id: 'recall', name: 'Recall', how: 'in Preview', what: 'a hand turns it to one place, then the next', type: MACRO, ...set({ demo: 'recall' }) },
  { id: 'wander', name: 'Wander', how: 'in Preview', what: 'drifts by itself, drawn and never sent', type: MACRO, ...set({ demo: 'wander' }) },
];

export const MACRO_PRESETS = buildComponentPresets({
  component: 'Macro',
  prefix: 'macro',
  groups: MACRO_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, knob: KNOB, lanes: LANES, links: LINKS, demo: DEMO },
});
