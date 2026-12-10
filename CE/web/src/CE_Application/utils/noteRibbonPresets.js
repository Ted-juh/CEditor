/**
 * noteRibbonPresets.js — the Note Ribbon's built-in presets: the Components showcase's sixteenth part
 * (docs/design/component-presets.md, The Note Ribbon), after the Chord Pad and Arp, in the library under
 * Note Ribbon.
 *
 *   Phase 1, what plays today: Attention, the whole strip.
 *   Phase 2, drawn from the touch and the notes it plays (utils/noteRibbonMotion.js): Touch, Notes,
 *   Glide, and Demo (a finger on the strip by itself in Preview).
 *
 * Refused with the reason where the strip cannot show one (animationPresetModel.js,
 * noteRibbonRefuses): the pull wants zones to pull to, and what the touch shows wants a hand that may
 * play the strip or a Demo that does.
 *
 * Ids `ce:noteribbon:<name>`, applied linked and carried by the panel as any other. All but Attention
 * are settings. Nothing in any of them is sent: the Demo's finger is drawn, never played.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const NOTE_RIBBON_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole strip' },
  { id: 'touch', label: 'Touch', note: 'the finger on the strip' },
  { id: 'notes', label: 'Notes', note: 'the notes it plays, and where they sit in the scale' },
  { id: 'glide', label: 'Glide', note: 'the pitch under the finger, gliding or snapped' },
  { id: 'demo', label: 'Demo', note: 'a finger on it by itself in Preview: drawn, never sent; a hand takes over' },
]);

const STRIP = 'NoteRibbon';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`NoteRibbon.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: STRIP,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: STRIP,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "play here"', type: STRIP,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: STRIP,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: STRIP,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const TOUCH = [
  { id: 'zone-glow', name: 'Zone glow', how: 'under the finger', what: 'the zone under the finger lights up', type: STRIP, ...set({ zoneGlow: true }) },
  { id: 'trail', name: 'Trail', how: 'as it slides', what: 'a trail of where the finger slid, fading', type: STRIP, ...set({ trail: true }) },
  { id: 'ripple', name: 'Ripple', how: 'as it lands', what: 'a ring spreads where the finger lands', type: STRIP, ...set({ ripple: true }) },
  { id: 'lift', name: 'Lift', how: 'while held', what: 'the touch grows while the finger is down', type: STRIP, ...set({ lift: true }) },
];

const NOTES = [
  { id: 'note-thrown', name: 'Note thrown', how: 'a new note', what: 'each note\'s name thrown up off its zone', type: STRIP, ...set({ noteThrown: true }) },
  { id: 'scale-degrees', name: 'Scale degrees', how: 'always', what: 'the scale\'s degrees on its zones, the one played lit', type: STRIP, ...set({ scaleDegrees: true }) },
  { id: 'interval', name: 'Interval', how: 'a new note', what: 'the step from the note before, as "M3 ↑"', type: STRIP, ...set({ interval: true }) },
  { id: 'afterglow', name: 'Afterglow', how: 'let go', what: 'the zones just played glow, fading', type: STRIP, ...set({ afterglow: true }) },
];

const GLIDE = [
  { id: 'pitch-bubble', name: 'Pitch bubble', how: 'under the finger', what: 'the note on the touch, and its cents in a glide', type: STRIP, ...set({ pitchBubble: true }) },
  { id: 'snap-pull', name: 'Snap pull', how: 'under the finger', what: 'the touch pulls to the centre of its zone', type: STRIP, ...set({ snapPull: true }) },
];

const DEMO = [
  { id: 'melody', name: 'Melody', how: 'in Preview', what: 'a tune in its key; never in a plug-in', type: STRIP, ...set({ demo: 'melody' }) },
  { id: 'glide', name: 'Glide', how: 'in Preview', what: 'a slide up, a vibrato, and back; never in a plug-in', type: STRIP, ...set({ demo: 'glide' }) },
  { id: 'arpeggio', name: 'Arpeggio', how: 'in Preview', what: 'up and down its chord; never in a plug-in', type: STRIP, ...set({ demo: 'arpeggio' }) },
];

export const NOTE_RIBBON_PRESETS = buildComponentPresets({
  component: 'Note Ribbon',
  prefix: 'noteribbon',
  groups: NOTE_RIBBON_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, touch: TOUCH, notes: NOTES, glide: GLIDE, demo: DEMO },
});
