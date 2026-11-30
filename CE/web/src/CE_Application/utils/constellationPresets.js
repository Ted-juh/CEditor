/**
 * constellationPresets.js — the Constellation's built-in presets: the Components showcase's twenty-fifth
 * part (docs/design/component-presets.md, The Constellation), after the Kinetic, in the library under
 * Constellation.
 *
 *   Phase 1, what plays today: Attention, the whole map.
 *   Phase 2, drawn from its probe, its stars and what it sends (utils/constellationMotion.js): Probe,
 *   Stars, Output, and Demo (the probe moved by itself in Preview).
 *
 * Refused with the reason where the map cannot show one (animationPresetModel.js, constellationRefuses):
 * what plays as the probe moves wants something to move it (its wander, a hand, a Demo); what draws the
 * blend wants it morphing; the light along the links wants the links shown.
 *
 * Ids `ce:constellation:<name>`, applied linked and carried by the panel as any other. All but
 * Attention are settings. Nothing in any of them is sent: the Demo moves the probe drawn, never the one
 * whose blend is sent.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const CONSTELLATION_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole map' },
  { id: 'probe', label: 'Probe', note: 'the probe as it travels the map' },
  { id: 'stars', label: 'Stars', note: 'the presets on the map' },
  { id: 'output', label: 'Output', note: 'what the map sends, and how its stars are joined' },
  { id: 'demo', label: 'Demo', note: 'the probe moved by itself in Preview: never sent; a hand takes over' },
]);

const CONSTELLATION = 'Constellation';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Constellation.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: CONSTELLATION,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: CONSTELLATION,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "pick a sound here"', type: CONSTELLATION,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: CONSTELLATION,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: CONSTELLATION,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PROBE = [
  { id: 'trail', name: 'Trail', how: 'as it moves', what: 'the probe\'s path left behind it, fading', type: CONSTELLATION, ...set({ probeTrail: true }) },
  { id: 'ripple', name: 'Ripple', how: 'as it moves', what: 'ripples from the probe as it travels', type: CONSTELLATION, ...set({ probeRipple: true }) },
  { id: 'weights', name: 'Weights', how: 'as it moves', what: 'a line to each star, as heavy as it weighs', type: CONSTELLATION, ...set({ blendLines: true }) },
  { id: 'recall-flash', name: 'Recall flash', how: 'a new star', what: 'the star it recalls flashes as it changes', type: CONSTELLATION, ...set({ recallFlash: true }) },
];

const STARS = [
  { id: 'twinkle', name: 'Twinkle', how: 'always', what: 'the stars twinkle, each at a pace of its own', type: CONSTELLATION, ...set({ twinkle: true }) },
  { id: 'halo', name: 'Halo', how: 'as it moves', what: 'each star\'s halo as big as its share', type: CONSTELLATION, ...set({ weightHalo: true }) },
  { id: 'name-thrown', name: 'Name thrown', how: 'a new star', what: 'the recalled star\'s name thrown up', type: CONSTELLATION, ...set({ nameThrown: true }) },
];

const OUTPUT = [
  { id: 'target-bars', name: 'Target bars', how: 'as it moves', what: 'a bar for each target along the foot', type: CONSTELLATION, ...set({ targetBars: true }) },
  { id: 'link-pulse', name: 'Link pulse', how: 'always', what: 'light travelling the links between stars', type: CONSTELLATION, ...set({ linkPulse: true }) },
];

const DEMO = [
  { id: 'drift', name: 'Drift', how: 'in Preview', what: 'the probe drifts over the map; never sent', type: CONSTELLATION, ...set({ demo: 'drift' }) },
  { id: 'tour', name: 'Tour', how: 'in Preview', what: 'a hand carries the probe star to star', type: CONSTELLATION, ...set({ demo: 'tour' }) },
];

export const CONSTELLATION_PRESETS = buildComponentPresets({
  component: 'Constellation',
  prefix: 'constellation',
  groups: CONSTELLATION_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, probe: PROBE, stars: STARS, output: OUTPUT, demo: DEMO },
});
