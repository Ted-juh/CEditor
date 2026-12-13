/**
 * phrasePresets.js — the Phrase Sequencer's built-in presets: the Components showcase's twenty-eighth
 * part (docs/design/component-presets.md, The Phrase), after the Router, in the library under Phrase.
 *
 *   Phase 1, what plays today: Attention, the whole grid.
 *   Phase 2, drawn from its head and its pattern (utils/phraseMotion.js): Play, Shape, and Demo (a pattern
 *   drawn by itself in Preview).
 *
 * Refused with the reason where the phrase cannot show one (animationPresetModel.js, phraseRefuses): what
 * plays as the head steps wants it running (or a Demo, which walks a head of its own); the contour wants
 * two notes to join; the bar flash wants more than one bar; the rows' light wants the gutter shown.
 *
 * Ids `ce:phrase:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo's notes are drawn, never played.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const PHRASE_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole grid' },
  { id: 'play', label: 'Play', note: 'the head as it plays the pattern' },
  { id: 'shape', label: 'Shape', note: 'the pattern read as a melody' },
  { id: 'demo', label: 'Demo', note: 'a pattern drawn by itself in Preview: never played; a hand takes over' },
]);

const PHRASE = 'Phrase';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Phrase.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: PHRASE,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: PHRASE,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "write the riff here"', type: PHRASE,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: PHRASE,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: PHRASE,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PLAY = [
  { id: 'column-glow', name: 'Column glow', how: 'as it plays', what: 'the playing column lit and outlined', type: PHRASE, ...set({ columnGlow: true }) },
  { id: 'note-flash', name: 'Note flash', how: 'a note plays', what: 'each note flashing as it plays', type: PHRASE, ...set({ noteFlash: true }) },
  { id: 'trail', name: 'Trail', how: 'as it plays', what: 'the columns just played lit behind the head', type: PHRASE, ...set({ headTrail: true }) },
  { id: 'note-thrown', name: 'Note thrown', how: 'a note plays', what: 'each note\'s name thrown up as it plays', type: PHRASE, ...set({ noteThrown: true }) },
];

const SHAPE = [
  { id: 'contour', name: 'Contour', how: 'always', what: 'a line through the melody, in time', type: PHRASE, ...set({ contour: true }) },
  { id: 'row-light', name: 'Row light', how: 'a note plays', what: 'the gutter\'s label lit for each row sounding', type: PHRASE, ...set({ rowLight: true }) },
  { id: 'bar-flash', name: 'Bar flash', how: 'each bar', what: 'the bar line flashing as the head crosses it', type: PHRASE, ...set({ barFlash: true }) },
  { id: 'velocity', name: 'Velocity', how: 'always', what: 'each note\'s velocity drawn in its cell', type: PHRASE, ...set({ velocityBars: true }) },
];

const DEMO = [
  { id: 'compose', name: 'Compose', how: 'in Preview', what: 'a hand paints a melody, then it plays; drawn', type: PHRASE, ...set({ demo: 'compose' }) },
  { id: 'transpose', name: 'Transpose', how: 'in Preview', what: 'the pattern moved up and down the scale', type: PHRASE, ...set({ demo: 'transpose' }) },
];

export const PHRASE_PRESETS = buildComponentPresets({
  component: 'Phrase',
  prefix: 'phrase',
  groups: PHRASE_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, play: PLAY, shape: SHAPE, demo: DEMO },
});
