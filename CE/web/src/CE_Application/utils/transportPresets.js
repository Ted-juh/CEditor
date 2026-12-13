/**
 * transportPresets.js — the Transport's built-in presets: the Components showcase's seventeenth part
 * (docs/design/component-presets.md, The Transport), after the Note Ribbon, in the library under
 * Transport.
 *
 *   Phase 1, what plays today: Attention, the whole transport.
 *   Phase 2, drawn from the clock (utils/transportMotion.js): Beat, Position, Tempo, and Demo (a clock
 *   drawn running by itself in Preview).
 *
 * Refused with the reason where the transport cannot show one (animationPresetModel.js,
 * transportRefuses): the loop wants a loop the transport keeps, the count-in a count-in, the swing a
 * swing, the bar's roll the readout it rolls.
 *
 * Ids `ce:transport:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. None of them runs, stops or moves the real clock: the Demo is drawn.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const TRANSPORT_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole transport' },
  { id: 'beat', label: 'Beat', note: 'the beat, to see without reading' },
  { id: 'position', label: 'Position', note: 'where it is in the bar, the song and the loop' },
  { id: 'tempo', label: 'Tempo', note: 'how fast, and how it swings' },
  { id: 'demo', label: 'Demo', note: 'a clock drawn running by itself in Preview: never the real one' },
]);

const TRANSPORT = 'Transport';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Transport.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: TRANSPORT,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.05 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: TRANSPORT,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "press Play"', type: TRANSPORT,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: TRANSPORT,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.06, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: TRANSPORT,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.06 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const BEAT_GROUP = [
  { id: 'beat-flash', name: 'Beat flash', how: 'on the beat', what: 'the face flashes on each beat, harder on the one', type: TRANSPORT, ...set({ beatFlash: true }) },
  { id: 'beat-lamps', name: 'Beat lamps', how: 'on the beat', what: 'a lamp for each beat of the bar, the one it is on lit', type: TRANSPORT, ...set({ beatLamps: true }) },
  { id: 'pendulum', name: 'Pendulum', how: 'on the beat', what: 'a metronome\'s needle swinging beat to beat', type: TRANSPORT, ...set({ pendulum: true }) },
  { id: 'downbeat-ring', name: 'Downbeat ring', how: 'each bar', what: 'a ring from the play button as each bar begins', type: TRANSPORT, ...set({ downbeatRing: true }) },
];

const POSITION = [
  { id: 'bar-odometer', name: 'Bar odometer', how: 'each bar', what: 'the bar number rolls over as each bar begins', type: TRANSPORT, ...set({ barOdometer: true }) },
  { id: 'bar-progress', name: 'Bar progress', how: 'as it plays', what: 'a line filling through each bar', type: TRANSPORT, ...set({ barProgress: true }) },
  { id: 'loop-sweep', name: 'Loop sweep', how: 'as it loops', what: 'where it is in its loop, along the top', type: TRANSPORT, ...set({ loopSweep: true }) },
  { id: 'count-in-thrown', name: 'Count-in thrown', how: 'counting in', what: 'the count-in\'s numbers thrown up over the face', type: TRANSPORT, ...set({ countInThrown: true }) },
];

const TEMPO = [
  { id: 'tempo-pulse', name: 'Tempo pulse', how: 'on the beat', what: 'the tempo\'s numbers pulse on each beat', type: TRANSPORT, ...set({ tempoPulse: true }) },
  { id: 'swing-lean', name: 'Swing lean', how: 'as it plays', what: 'the off-beats drawn as late as the swing plays them', type: TRANSPORT, ...set({ swingLean: true }) },
];

const DEMO = [
  { id: 'run', name: 'Run', how: 'in Preview', what: 'a clock drawn running; never the real one', type: TRANSPORT, ...set({ demo: 'run' }) },
  { id: 'count-in-and-run', name: 'Count-in and run', how: 'in Preview', what: 'a count-in, then running; never the real clock', type: TRANSPORT, ...set({ demo: 'countin' }) },
];

export const TRANSPORT_PRESETS = buildComponentPresets({
  component: 'Transport',
  prefix: 'transport',
  groups: TRANSPORT_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, beat: BEAT_GROUP, position: POSITION, tempo: TEMPO, demo: DEMO },
});
