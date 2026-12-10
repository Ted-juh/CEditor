/**
 * imagePresets.js — the Image's built-in presets: the Components showcase's forty-sixth part
 * (docs/design/component-presets.md, The Image), after the Scroll area, in the library under Image.
 *
 * An Image is a picture on a panel: a photograph of the instrument, a logo, a backdrop. So:
 *
 *   Phase 1, what plays today: Attention, the whole picture.
 *   Phase 2, drawn, its own (utils/imageMotion.js): Picture (drifting, developing, wiped on), Light (a sheen,
 *   a tilt toward the pointer) and Demo (Look around: a hand going round, in Preview only).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, imageRefuses): any of it on an
 * Image with no picture.
 *
 * Ids `ce:image:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings of the Image section. An Image sends nothing.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const IMAGE_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole picture' },
  { id: 'picture', label: 'Picture', note: 'the picture itself: drifting, developing, wiped on' },
  { id: 'light', label: 'Light', note: 'light on it: a sheen, a tilt toward the pointer' },
  { id: 'demo', label: 'Demo', note: 'a hand going round, in Preview only' },
]);

const IMAGE = 'Image';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Image.${key}`, value])));

const ATTENTION = [
  { id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: IMAGE,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.05 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: IMAGE,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.55 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "look here"', type: IMAGE,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -8 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) } },
  { id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: IMAGE,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.4, opacity: 0 }, { at: 0.6, scale: 1.04, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) } },
  { id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: IMAGE,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.05 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) } },
];

const PICTURE = [
  { id: 'drift', name: 'Drift', how: 'always', what: 'slowly zooming and panning across', type: IMAGE, ...set({ drift: true }) },
  { id: 'develop', name: 'Develop', how: 'panel opens', what: 'from grey, soft and pale to itself', type: IMAGE, ...set({ develop: true }) },
  { id: 'reveal', name: 'Reveal', how: 'panel opens', what: 'wiped on from its left edge', type: IMAGE, ...set({ reveal: true }) },
];

const LIGHT = [
  { id: 'sheen', name: 'Sheen', how: 'always', what: 'a sheen sweeping across now and then', type: IMAGE, ...set({ sheen: true }) },
  { id: 'tilt', name: 'Tilt', how: 'under the pointer', what: 'tilting toward the pointer, a glare where it is', type: IMAGE, ...set({ tilt: true }) },
];

const DEMO = [
  { id: 'look-around', name: 'Look around', how: 'in Preview', what: 'a hand going round, tilting it as it goes', type: IMAGE, ...set({ demo: 'look' }) },
];

export const IMAGE_PRESETS = buildComponentPresets({
  component: 'Image',
  prefix: 'image',
  groups: IMAGE_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, picture: PICTURE, light: LIGHT, demo: DEMO },
});
