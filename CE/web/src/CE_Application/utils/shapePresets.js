/**
 * shapePresets.js — the Shape's built-in presets: the Components showcase's forty-third part
 * (docs/design/component-presets.md, The Shape), after the Progress bar, in the library under Shape.
 *
 * A Shape is a vector primitive on a panel: a plate, a ring, a star, a line. So:
 *
 *   Phase 1, what plays today: Attention, the whole shape.
 *   Phase 2, drawn, its own (utils/shapeMotion.js): Line (drawn on, dashes marching, a trace), Body (a spin,
 *   rings spreading, a glow) and Demo (Morph: other kinds in turn, in Preview only).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, shapeRefuses): what plays about an
 * outline on a line, which has none.
 *
 * Ids `ce:shape:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings of the Shape section. A Shape sends nothing.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const SHAPE_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole shape' },
  { id: 'line', label: 'Line', note: 'its outline: drawn, marching, traced' },
  { id: 'body', label: 'Body', note: 'the whole shape: turning, spreading, glowing' },
  { id: 'demo', label: 'Demo', note: 'other kinds in turn, in Preview only' },
]);

const SHAPE = 'Shape';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Shape.${key}`, value])));

const ATTENTION = [
  { id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: SHAPE,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.08 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: SHAPE,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.5 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "look here"', type: SHAPE,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) } },
  { id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: SHAPE,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.08, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) } },
  { id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: SHAPE,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.08 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) } },
];

const LINE = [
  { id: 'draw-on', name: 'Draw on', how: 'panel opens', what: 'its outline drawn on, as by a pen', type: SHAPE, ...set({ drawOn: true }) },
  { id: 'march', name: 'March', how: 'always', what: 'dashes marching round its outline', type: SHAPE, ...set({ dashMarch: true }) },
  { id: 'trace', name: 'Trace', how: 'always', what: 'a bright trace running along its outline', type: SHAPE, ...set({ trace: true }) },
];

const BODY = [
  { id: 'spin', name: 'Spin', how: 'always', what: 'turning slowly about its centre', type: SHAPE, ...set({ spin: true }) },
  { id: 'ripple', name: 'Ripple', how: 'always', what: 'rings of its outline spreading from it', type: SHAPE, ...set({ ripple: true }) },
  { id: 'glow', name: 'Glow', how: 'always', what: 'a glow breathing about it', type: SHAPE, ...set({ glow: true }) },
];

const DEMO = [
  { id: 'morph', name: 'Morph', how: 'in Preview', what: 'a circle, a triangle, a hexagon, a star, and back', type: SHAPE, ...set({ demo: 'morph' }) },
];

export const SHAPE_PRESETS = buildComponentPresets({
  component: 'Shape',
  prefix: 'shape',
  groups: SHAPE_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, line: LINE, body: BODY, demo: DEMO },
});
