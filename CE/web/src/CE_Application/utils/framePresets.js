/**
 * framePresets.js — the Group's and the Container's built-in presets: the Components showcase's forty-seventh
 * part (docs/design/component-presets.md, The Group and the Container), after the Image, in the library under
 * Group and Container. One set for both: they share the Frame section, a Group being a Container with a title.
 *
 * A Group or a Container is a section of a panel: the oscillator's controls, the envelope's, a mixer strip.
 * So:
 *
 *   Phase 1, what plays today: Attention, the whole frame and what it holds.
 *   Phase 2, drawn, its own (utils/frameMotion.js): Frame (a light round the border, brackets, a glow), Inside
 *   (lit while a hand is in it, what it holds arriving) and Demo (Spotlight: a light from control to control,
 *   in Preview only).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, frameRefuses): what plays on what it
 * holds, on one that holds nothing.
 *
 * Ids `ce:group:<name>`, applied linked and carried by the panel as any other. All but Attention are settings
 * of the Frame section. A frame sends nothing of its own.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const FRAME_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole section' },
  { id: 'frame', label: 'Frame', note: 'its edge: a light round it, brackets, a glow' },
  { id: 'inside', label: 'Inside', note: 'what it holds: lit while used, arriving one by one' },
  { id: 'demo', label: 'Demo', note: 'a light from control to control, in Preview only' },
]);

const GROUP = 'Group';
const CONTAINER = 'Container';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Frame.${key}`, value])));

// A section is large: it swells and jumps less than a control does.
const ATTENTION = [
  { id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: GROUP,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.03 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: GROUP,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "look here"', type: GROUP,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -6 }, { at: 0.55, y: 0 }, { at: 0.75, y: -2 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) } },
  { id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: GROUP,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.6, opacity: 0 }, { at: 0.6, scale: 1.02, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) } },
  { id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: GROUP,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.03 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) } },
];

const FRAME = [
  { id: 'trace', name: 'Trace', how: 'always', what: 'a light running round the border', type: CONTAINER, ...set({ trace: true }) },
  { id: 'brackets', name: 'Brackets', how: 'panel opens', what: 'brackets drawn in at the corners', type: CONTAINER, ...set({ brackets: true }) },
  { id: 'glow', name: 'Glow', how: 'always', what: 'the border glowing, breathing', type: CONTAINER, ...set({ glow: true }) },
];

const INSIDE = [
  { id: 'lit', name: 'Lit', how: 'while used', what: 'lit while a hand is on something in it', type: GROUP, ...set({ lit: true }) },
  { id: 'cascade', name: 'Cascade', how: 'panel opens', what: 'what it holds arriving one after another', type: GROUP, ...set({ cascade: true }) },
];

const DEMO = [
  { id: 'spotlight', name: 'Spotlight', how: 'in Preview', what: 'a light going from control to control', type: GROUP, ...set({ demo: 'spotlight' }) },
];

export const FRAME_PRESETS = buildComponentPresets({
  component: 'Group and Container',
  prefix: 'group',
  groups: FRAME_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, frame: FRAME, inside: INSIDE, demo: DEMO },
});
