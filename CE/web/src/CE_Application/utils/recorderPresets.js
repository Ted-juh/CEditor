/**
 * recorderPresets.js — the Phrase Recorder's built-in presets: the Components showcase's twenty-second
 * part (docs/design/component-presets.md, The Recorder), after the Turing machine, in the library under
 * Recorder.
 *
 *   Phase 1, what plays today: Attention, the whole recorder.
 *   Phase 2, drawn from its take, its playhead and its recording (utils/recorderMotion.js): Playback,
 *   Record, Take, and Demo (a take played, or recorded, by itself in Preview).
 *
 * Refused with the reason where the recorder cannot show one (animationPresetModel.js, recorderRefuses):
 * what plays back wants it playing (or a Demo); what plays as it records wants a hand that may arm it
 * (or the Record demo); the row's light wants the gutter; the count-in wants one to count.
 *
 * Ids `ce:recorder:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo draws a take, never a note played out.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const RECORDER_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole recorder' },
  { id: 'playback', label: 'Playback', note: 'the take as it plays' },
  { id: 'record', label: 'Record', note: 'a take as it is laid down' },
  { id: 'take', label: 'Take', note: 'what was played, at a glance' },
  { id: 'demo', label: 'Demo', note: 'a take played or recorded by itself in Preview: no note sent; a hand takes over' },
]);

const RECORDER = 'Recorder';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Recorder.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: RECORDER,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: RECORDER,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "record it here"', type: RECORDER,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: RECORDER,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: RECORDER,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PLAYBACK = [
  { id: 'note-flash', name: 'Note flash', how: 'as it plays', what: 'each note lit as the playhead plays it', type: RECORDER, ...set({ noteFlash: true }) },
  { id: 'head-glow', name: 'Head glow', how: 'as it plays', what: 'a glow along the playhead', type: RECORDER, ...set({ headGlow: true }) },
  { id: 'note-thrown', name: 'Note thrown', how: 'as it plays', what: 'each note\'s name thrown up as it starts', type: RECORDER, ...set({ noteThrown: true }) },
  { id: 'row-light', name: 'Row light', how: 'as it plays', what: 'the row of each note sounding lit, its name too', type: RECORDER, ...set({ rowLight: true }) },
];

const RECORD = [
  { id: 'rec-pulse', name: 'Rec pulse', how: 'while recording', what: 'the face rimmed in red; it blinks while armed', type: RECORDER, ...set({ recPulse: true }) },
  { id: 'ink', name: 'Ink', how: 'while recording', what: 'a note being played in, a bright tip on it', type: RECORDER, ...set({ inkTip: true }) },
  { id: 'layers', name: 'Layers', how: 'overdub', what: 'older passes fading back under the newest', type: RECORDER, ...set({ passFade: true }) },
  { id: 'count-in', name: 'Count-in', how: 'while armed', what: 'the count-in\'s beats, large across the roll', type: RECORDER, ...set({ countInBig: true }) },
];

const TAKE = [
  { id: 'velocity', name: 'Velocity', how: 'always', what: 'a stalk under each note, as hard as it was hit', type: RECORDER, ...set({ velocityStalks: true }) },
  { id: 'contour', name: 'Contour', how: 'always', what: 'the melody\'s line through its notes', type: RECORDER, ...set({ contour: true }) },
  { id: 'loop-seam', name: 'Loop seam', how: 'each lap', what: 'the roll flashes as the playhead comes round', type: RECORDER, ...set({ seamFlash: true }) },
];

const DEMO = [
  { id: 'play', name: 'Play', how: 'in Preview', what: 'a take played by itself; no note sent', type: RECORDER, ...set({ demo: 'play' }) },
  { id: 'record', name: 'Record', how: 'in Preview', what: 'counted in, recorded, overdubbed, by itself', type: RECORDER, ...set({ demo: 'record' }) },
];

export const RECORDER_PRESETS = buildComponentPresets({
  component: 'Recorder',
  prefix: 'recorder',
  groups: RECORDER_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, playback: PLAYBACK, record: RECORD, take: TAKE, demo: DEMO },
});
