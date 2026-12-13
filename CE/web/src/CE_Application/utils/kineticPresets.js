/**
 * kineticPresets.js — the Kinetic's built-in presets: the Components showcase's twenty-fourth part
 * (docs/design/component-presets.md, The Kinetic), after the Orbit, in the library under Kinetic.
 *
 *   Phase 1, what plays today: Attention, the whole box.
 *   Phase 2, drawn from its ball, its walls and what it sends (utils/kineticMotion.js): Ball, Walls,
 *   Output, and Demo (a ball of its own moved by itself in Preview).
 *
 * Refused with the reason where the box cannot show one (animationPresetModel.js, kineticRefuses): what
 * plays as the ball flies wants it flying (or a Demo, which flies its own); what plays on the walls wants
 * them shown; what plays as a hand lets go wants a hand that may fling it.
 *
 * Ids `ce:kinetic:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo's ball is drawn, never the one sent.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const KINETIC_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole box' },
  { id: 'ball', label: 'Ball', note: 'the ball in flight' },
  { id: 'walls', label: 'Walls', note: 'the ball meeting a wall' },
  { id: 'output', label: 'Output', note: 'what the ball sends, and where it is read' },
  { id: 'demo', label: 'Demo', note: 'a ball of its own moved by itself in Preview: never sent; a hand takes over' },
]);

const KINETIC = 'Kinetic';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Kinetic.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: KINETIC,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: KINETIC,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "throw this one"', type: KINETIC,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: KINETIC,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: KINETIC,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const BALL = [
  { id: 'squash', name: 'Squash', how: 'as it flies', what: 'stretched in flight, squashed against a wall', type: KINETIC, ...set({ squash: true }) },
  { id: 'heat', name: 'Heat', how: 'as it flies', what: 'the ball glows hotter the faster it goes', type: KINETIC, ...set({ speedGlow: true }) },
  { id: 'ghosts', name: 'Ghosts', how: 'as it flies', what: 'ghosts of the ball left behind it', type: KINETIC, ...set({ ghosts: true }) },
  { id: 'arrow', name: 'Arrow', how: 'as it flies', what: 'an arrow the way it flies, as long as it is fast', type: KINETIC, ...set({ velocityArrow: true }) },
];

const WALLS = [
  { id: 'wall-flash', name: 'Wall flash', how: 'each bounce', what: 'the wall it hits flashes where it hit', type: KINETIC, ...set({ wallFlash: true }) },
  { id: 'impact-ring', name: 'Impact ring', how: 'each bounce', what: 'a ring spreads from where it hit', type: KINETIC, ...set({ impactRing: true }) },
  { id: 'bounce-count', name: 'Bounce count', how: 'each bounce', what: 'the bounces counted in the corner', type: KINETIC, ...set({ bounceCount: true }) },
];

const OUTPUT = [
  { id: 'crosshair', name: 'Crosshair', how: 'as it flies', what: 'lines to the edges, where x and y are read', type: KINETIC, ...set({ crosshair: true }) },
  { id: 'speed-meter', name: 'Speed meter', how: 'as it flies', what: 'a meter of how fast it goes, what it sends', type: KINETIC, ...set({ speedMeter: true }) },
  { id: 'gate-lamp', name: 'Gate lamp', how: 'each bounce', what: 'a lamp lit as the bounce gate fires', type: KINETIC, ...set({ gateLamp: true }) },
];

const DEMO = [
  { id: 'fling', name: 'Fling', how: 'in Preview', what: 'a hand flings a ball of its own; never sent', type: KINETIC, ...set({ demo: 'fling' }) },
  { id: 'tilt', name: 'Tilt', how: 'in Preview', what: 'a ball of its own falls as the box tips', type: KINETIC, ...set({ demo: 'tilt' }) },
];

export const KINETIC_PRESETS = buildComponentPresets({
  component: 'Kinetic',
  prefix: 'kinetic',
  groups: KINETIC_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, ball: BALL, walls: WALLS, output: OUTPUT, demo: DEMO },
});
