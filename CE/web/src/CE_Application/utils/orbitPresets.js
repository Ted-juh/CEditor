/**
 * orbitPresets.js — the Orbit's built-in presets: the Components showcase's twenty-third part
 * (docs/design/component-presets.md, The Orbit), after the Recorder, in the library under Orbit.
 *
 *   Phase 1, what plays today: Attention, the whole orbit.
 *   Phase 2, drawn from its paths, its outputs and how its satellites stand to one another
 *   (utils/orbitMotion.js): Paths, Output, Links, and Demo (the orbit moved by itself in Preview).
 *
 * Refused with the reason where the orbit cannot show one (animationPresetModel.js, orbitRefuses): what
 * plays as the satellites go round wants them going round (or the Speed demo); what lights a ring wants
 * the rings shown; what joins satellites wants two of them.
 *
 * Ids `ce:orbit:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo moves the satellites drawn, never the ones sent.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const ORBIT_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole orbit' },
  { id: 'paths', label: 'Paths', note: 'the satellites going round' },
  { id: 'output', label: 'Output', note: 'what each satellite sends, and where it comes from' },
  { id: 'links', label: 'Links', note: 'how the satellites stand to one another' },
  { id: 'demo', label: 'Demo', note: 'the orbit moved by itself in Preview: never sent; a hand takes over' },
]);

const ORBIT = 'Orbit';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Orbit.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: ORBIT,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: ORBIT,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "watch this one"', type: ORBIT,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: ORBIT,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: ORBIT,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PATHS = [
  { id: 'path-arc', name: 'Path arc', how: 'as it turns', what: 'each ring lit for a stretch behind its satellite', type: ORBIT, ...set({ pathArc: true }) },
  { id: 'lap-flash', name: 'Lap flash', how: 'each lap', what: 'a ring flashes as its satellite comes round', type: ORBIT, ...set({ lapFlash: true }) },
  { id: 'hub-pulse', name: 'Hub pulse', how: 'each cycle', what: 'the hub pulses as the whole cycle begins', type: ORBIT, ...set({ hubPulse: true }) },
  { id: 'edge-ticks', name: 'Edge ticks', how: 'as it turns', what: 'ticks round the edge lit as satellites pass', type: ORBIT, ...set({ edgeTicks: true }) },
];

const OUTPUT = [
  { id: 'meters', name: 'Meters', how: 'as it turns', what: 'a meter for each satellite: what it sends', type: ORBIT, ...set({ meters: true }) },
  { id: 'peak-spark', name: 'Peak spark', how: 'at a peak', what: 'a spark at the top of each satellite\'s swing', type: ORBIT, ...set({ peakSpark: true }) },
  { id: 'shadow', name: 'Shadow', how: 'as it turns', what: 'each satellite\'s shadow on the axis it is read on', type: ORBIT, ...set({ shadow: true }) },
  { id: 'scope', name: 'Scope', how: 'as it turns', what: 'each output traced over the last while', type: ORBIT, ...set({ scope: true }) },
];

const LINKS = [
  { id: 'links', name: 'Links', how: 'as it turns', what: 'lines between satellites, brighter the closer', type: ORBIT, ...set({ links: true }) },
  { id: 'line-up', name: 'Line-up', how: 'lined up', what: 'a flash from the hub where two line up', type: ORBIT, ...set({ lineUp: true }) },
];

const DEMO = [
  { id: 'drag', name: 'Drag', how: 'in Preview', what: 'a hand moves a satellite to a new orbit at a time', type: ORBIT, ...set({ demo: 'drag' }) },
  { id: 'speed', name: 'Speed', how: 'in Preview', what: 'the orbit speeds up and slows; never sent', type: ORBIT, ...set({ demo: 'speed' }) },
];

export const ORBIT_PRESETS = buildComponentPresets({
  component: 'Orbit',
  prefix: 'orbit',
  groups: ORBIT_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, paths: PATHS, output: OUTPUT, links: LINKS, demo: DEMO },
});
