/**
 * harmoniserPresets.js — the Harmoniser's built-in presets: the Components showcase's thirtieth part
 * (docs/design/component-presets.md, The Harmoniser), after the Setlist, in the library under Harmoniser.
 *
 *   Phase 1, what plays today: Attention, the whole keyboard.
 *   Phase 2, drawn from what is played and what it adds (utils/harmoniserMotion.js): Chord, Keys, and Demo
 *   (a melody or the scale played by itself in Preview).
 *
 * Refused with the reason where the harmoniser cannot show one (animationPresetModel.js,
 * harmoniserRefuses): what draws the added notes wants a harmony that adds some.
 *
 * Ids `ce:harmoniser:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo's notes are drawn, never played.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const HARMONISER_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole keyboard' },
  { id: 'chord', label: 'Chord', note: 'the harmony, and how it is built on the note played' },
  { id: 'keys', label: 'Keys', note: 'the keys as they sound and let go' },
  { id: 'demo', label: 'Demo', note: 'notes played by themselves in Preview: never sent; a key takes over' },
]);

const HARMONISER = 'Harmoniser';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Harmoniser.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: HARMONISER,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: HARMONISER,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "play one note here"', type: HARMONISER,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: HARMONISER,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: HARMONISER,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const CHORD = [
  { id: 'bloom', name: 'Bloom', how: 'a new chord', what: 'the added notes blooming out from the played one', type: HARMONISER, ...set({ bloom: true }) },
  { id: 'arcs', name: 'Arcs', how: 'as it sounds', what: 'arcs from the played key to each added one', type: HARMONISER, ...set({ arcs: true }) },
  { id: 'name-thrown', name: 'Name thrown', how: 'a new chord', what: 'the chord\'s name thrown up as it changes', type: HARMONISER, ...set({ nameThrown: true }) },
  { id: 'intervals', name: 'Intervals', how: 'as it sounds', what: 'each added key marked with its interval', type: HARMONISER, ...set({ intervals: true }) },
];

const KEYS = [
  { id: 'glow', name: 'Glow', how: 'as it sounds', what: 'the sounding keys glowing', type: HARMONISER, ...set({ keyGlow: true }) },
  { id: 'release', name: 'Release', how: 'a key let go', what: 'a chord let go fading, not snapping off', type: HARMONISER, ...set({ releaseFade: true }) },
  { id: 'note-names', name: 'Note names', how: 'as it sounds', what: 'each sounding key\'s name at its foot', type: HARMONISER, ...set({ noteNames: true }) },
];

const DEMO = [
  { id: 'melody', name: 'Melody', how: 'in Preview', what: 'a hand plays a tune, harmonised; never sent', type: HARMONISER, ...set({ demo: 'melody' }) },
  { id: 'scale', name: 'Scale', how: 'in Preview', what: 'the scale walked up and down, each chord shown', type: HARMONISER, ...set({ demo: 'scale' }) },
];

export const HARMONISER_PRESETS = buildComponentPresets({
  component: 'Harmoniser',
  prefix: 'harmoniser',
  groups: HARMONISER_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, chord: CHORD, keys: KEYS, demo: DEMO },
});
