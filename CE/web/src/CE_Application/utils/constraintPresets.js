/**
 * constraintPresets.js — the Constraint Cell's built-in presets: the Components showcase's thirty-second
 * part (docs/design/component-presets.md, The Constraint), after the Split Zone, in the library under
 * Constraint.
 *
 *   Phase 1, what plays today: Attention, the whole cell.
 *   Phase 2, drawn from its rule and its bars (utils/constraintMotion.js): Rule, Bars, and Demo (the bars
 *   dragged by themselves in Preview).
 *
 * Refused with the reason where the cell cannot show one (animationPresetModel.js, constraintRefuses): what
 * shows the rule at work wants a rule and two members; the stack wants a sum.
 *
 * Ids `ce:constraint:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo moves the bars drawn, never the values sent.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const CONSTRAINT_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole cell' },
  { id: 'rule', label: 'Rule', note: 'the rule answering a move' },
  { id: 'bars', label: 'Bars', note: 'each bar, and how far it moved' },
  { id: 'demo', label: 'Demo', note: 'the bars dragged by themselves in Preview: never sent; a hand takes over' },
]);

const CONSTRAINT = 'Constraint';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Constraint.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: CONSTRAINT,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: CONSTRAINT,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "balance them here"', type: CONSTRAINT,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: CONSTRAINT,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: CONSTRAINT,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const RULE = [
  { id: 'push', name: 'Push', how: 'a bar moved', what: 'an arrow on each bar the rule pushed', type: CONSTRAINT, ...set({ pushArrows: true }) },
  { id: 'stack', name: 'Stack', how: 'always', what: 'a sum\'s members stacked to their total', type: CONSTRAINT, ...set({ sumStack: true }) },
  { id: 'chain-pulse', name: 'Chain pulse', how: 'a bar moved', what: 'light along the chain from the bar moved', type: CONSTRAINT, ...set({ chainPulse: true }) },
  { id: 'badge-flash', name: 'Badge flash', how: 'a bar moved', what: 'the rule\'s badge flashing as it acts', type: CONSTRAINT, ...set({ badgeFlash: true }) },
];

const BARS = [
  { id: 'ghosts', name: 'Ghosts', how: 'a bar moved', what: 'each bar\'s height before the move, fading', type: CONSTRAINT, ...set({ ghosts: true }) },
  { id: 'glow', name: 'Glow', how: 'a bar held', what: 'the bar a hand drives, glowing', type: CONSTRAINT, ...set({ driverGlow: true }) },
  { id: 'deltas', name: 'Deltas', how: 'a bar moved', what: 'each change written over its bar', type: CONSTRAINT, ...set({ deltas: true }) },
];

const DEMO = [
  { id: 'drag', name: 'Drag', how: 'in Preview', what: 'a hand swings the first bar; the rule answers', type: CONSTRAINT, ...set({ demo: 'drag' }) },
  { id: 'cycle', name: 'Cycle', how: 'in Preview', what: 'a hand takes each bar in turn; never sent', type: CONSTRAINT, ...set({ demo: 'cycle' }) },
];

export const CONSTRAINT_PRESETS = buildComponentPresets({
  component: 'Constraint',
  prefix: 'constraint',
  groups: CONSTRAINT_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, rule: RULE, bars: BARS, demo: DEMO },
});
