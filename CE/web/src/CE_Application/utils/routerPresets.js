/**
 * routerPresets.js — the Expression Router's built-in presets: the Components showcase's twenty-seventh
 * part (docs/design/component-presets.md, The Router), after the Timbre, in the library under Router.
 *
 *   Phase 1, what plays today: Attention, the whole router.
 *   Phase 2, drawn from its input, its curve and its lanes (utils/routerMotion.js): Input, Curve, Lanes,
 *   and Demo (the input moved by itself in Preview).
 *
 * Refused with the reason where the router cannot show one (animationPresetModel.js, routerRefuses): the
 * curve's light wants a curve; a node's flash wants a node between the ends; what draws on the lanes wants
 * a destination it sends to.
 *
 * Ids `ce:router:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo moves the input drawn, never the one whose shape
 * is sent.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const ROUTER_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole router' },
  { id: 'input', label: 'Input', note: 'what comes in, from the controller' },
  { id: 'curve', label: 'Curve', note: 'the input shaped by the transfer curve' },
  { id: 'lanes', label: 'Lanes', note: 'what the router sends to each destination' },
  { id: 'demo', label: 'Demo', note: 'the input moved by itself in Preview: never sent; a hand takes over' },
]);

const ROUTER = 'Router';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Router.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: ROUTER,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: ROUTER,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "move the wheel here"', type: ROUTER,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: ROUTER,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: ROUTER,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const INPUT = [
  { id: 'history', name: 'History', how: 'as it moves', what: 'the input\'s last two seconds across its bar', type: ROUTER, ...set({ inputHistory: true }) },
  { id: 'lamp', name: 'Lamp', how: 'as it moves', what: 'the source\'s lamp flaring as the input moves', type: ROUTER, ...set({ sourceLamp: true }) },
  { id: 'value', name: 'Value', how: 'always', what: 'the input as the controller sends it, 0 to 127', type: ROUTER, ...set({ inputValue: true }) },
];

const CURVE = [
  { id: 'trace', name: 'Trace', how: 'as it moves', what: 'the output\'s path along the curve, fading', type: ROUTER, ...set({ curveTrace: true }) },
  { id: 'light', name: 'Light', how: 'as it moves', what: 'the curve lit up to where the input is', type: ROUTER, ...set({ curveGlow: true }) },
  { id: 'node-flash', name: 'Node flash', how: 'a node passed', what: 'a node flashing as the input passes it', type: ROUTER, ...set({ nodeFlash: true }) },
];

const LANES = [
  { id: 'wires', name: 'Wires', how: 'as it moves', what: 'wires from the curve to each lane, lit by flow', type: ROUTER, ...set({ laneWires: true }) },
  { id: 'peak-hold', name: 'Peak hold', how: 'as it moves', what: 'each lane\'s peak held a moment, then falling', type: ROUTER, ...set({ peakHold: true }) },
  { id: 'glow', name: 'Glow', how: 'always', what: 'each lane glowing with what it sends', type: ROUTER, ...set({ laneGlow: true }) },
];

const DEMO = [
  { id: 'sweep', name: 'Sweep', how: 'in Preview', what: 'a hand rolls the wheel up and down; never sent', type: ROUTER, ...set({ demo: 'sweep' }) },
  { id: 'breath', name: 'Breath', how: 'in Preview', what: 'a breath swells and lets go; never sent', type: ROUTER, ...set({ demo: 'breath' }) },
];

export const ROUTER_PRESETS = buildComponentPresets({
  component: 'Router',
  prefix: 'router',
  groups: ROUTER_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, input: INPUT, curve: CURVE, lanes: LANES, demo: DEMO },
});
