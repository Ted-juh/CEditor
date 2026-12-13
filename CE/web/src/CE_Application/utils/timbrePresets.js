/**
 * timbrePresets.js — the Timbre Space's built-in presets: the Components showcase's twenty-sixth part
 * (docs/design/component-presets.md, The Timbre), after the Constellation, in the library under Timbre.
 *
 *   Phase 1, what plays today: Attention, the whole pad.
 *   Phase 2, drawn from its puck, its anchors and what it sends (utils/timbreMotion.js): Puck, Anchors,
 *   Output, and Demo (the puck moved by itself in Preview).
 *
 * Refused with the reason where the pad cannot show one (animationPresetModel.js, timbreRefuses): what
 * plays as the puck moves wants something to move it (a hand, a Demo); what draws on the anchors wants
 * them shown; the bars want a target; the ring wants two anchors to divide it.
 *
 * Ids `ce:timbre:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo moves the puck drawn, never the one whose blend is
 * sent.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const TIMBRE_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole pad' },
  { id: 'puck', label: 'Puck', note: 'the puck as it moves over the pad' },
  { id: 'anchors', label: 'Anchors', note: 'the patches the puck blends' },
  { id: 'output', label: 'Output', note: 'what the pad sends, and how the blend divides' },
  { id: 'demo', label: 'Demo', note: 'the puck moved by itself in Preview: never sent; a hand takes over' },
]);

const TIMBRE = 'Timbre';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Timbre.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: TIMBRE,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: TIMBRE,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "shape the sound here"', type: TIMBRE,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: TIMBRE,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: TIMBRE,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PUCK = [
  { id: 'trail', name: 'Trail', how: 'as it moves', what: 'the puck\'s path left behind it, fading', type: TIMBRE, ...set({ puckTrail: true }) },
  { id: 'ripple', name: 'Ripple', how: 'as it moves', what: 'ripples from the puck as it travels', type: TIMBRE, ...set({ puckRipple: true }) },
  { id: 'tint', name: 'Tint', how: 'as it moves', what: 'the puck\'s glow in the colours it blends', type: TIMBRE, ...set({ puckTint: true }) },
  { id: 'crosshair', name: 'Crosshair', how: 'as it moves', what: 'lines to the axes, with where it reads', type: TIMBRE, ...set({ crosshair: true }) },
];

const ANCHORS = [
  { id: 'weights', name: 'Weights', how: 'as it moves', what: 'a line to each anchor, as heavy as it weighs', type: TIMBRE, ...set({ weightLines: true }) },
  { id: 'swell', name: 'Swell', how: 'as it moves', what: 'each anchor swelling with its share', type: TIMBRE, ...set({ anchorSwell: true }) },
  { id: 'name-thrown', name: 'Name thrown', how: 'a new lead', what: 'the leading anchor\'s name thrown up', type: TIMBRE, ...set({ nameThrown: true }) },
];

const OUTPUT = [
  { id: 'target-bars', name: 'Target bars', how: 'as it moves', what: 'a bar for each target: what the pad sends', type: TIMBRE, ...set({ targetBars: true }) },
  { id: 'blend-ring', name: 'Blend ring', how: 'as it moves', what: 'a ring round the puck, shared by the blend', type: TIMBRE, ...set({ blendRing: true }) },
];

const DEMO = [
  { id: 'wander', name: 'Wander', how: 'in Preview', what: 'the puck wanders over the pad; never sent', type: TIMBRE, ...set({ demo: 'wander' }) },
  { id: 'visit', name: 'Visit', how: 'in Preview', what: 'a hand carries the puck anchor to anchor', type: TIMBRE, ...set({ demo: 'visit' }) },
];

export const TIMBRE_PRESETS = buildComponentPresets({
  component: 'Timbre',
  prefix: 'timbre',
  groups: TIMBRE_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, puck: PUCK, anchors: ANCHORS, output: OUTPUT, demo: DEMO },
});
