/**
 * stepSequencerPresets.js — the Step Sequencer's built-in presets: the Components showcase's
 * eleventh part (docs/design/component-presets.md, The Step Sequencer), after the XY pad, in the
 * library under Step Sequencer.
 *
 *   Phase 1, what plays today: Attention, the whole sequencer.
 *   Phase 2, drawn from what it plays (utils/stepSequencerMotion.js): Playhead (how the step it is on
 *   is shown), Trigger (a step as it plays), Grid (the beats and the cycle), Words (what it plays,
 *   read), Edit (steps switched by hand) and Demo (it walks its pattern by itself in Preview).
 *
 * Ids `ce:stepseq:<name>`, applied linked and carried by the panel as any other. All but Attention
 * are settings, as the XY pad's are: how the sequencer draws, not an animation laid over it. Nothing
 * in any of them is sent: the Demo walks the drawn playhead and fires no step.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const STEP_SEQUENCER_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole sequencer' },
  { id: 'playhead', label: 'Playhead', note: 'how the step it is on is shown' },
  { id: 'trigger', label: 'Trigger', note: 'a step as it plays: its lit cells, its rows' },
  { id: 'grid', label: 'Grid', note: 'the beats and the cycle, and how hard each step is' },
  { id: 'words', label: 'Words', note: 'what it plays, to read' },
  { id: 'edit', label: 'Edit', note: 'steps switched by hand in Preview' },
  { id: 'demo', label: 'Demo', note: 'it walks its pattern by itself in Preview: drawn, never sent' },
]);

const SEQ = 'StepSequencer';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (key, value = true) => settings({ [`StepSequencer.${key}`]: value });

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: SEQ,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.03 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: SEQ,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "play this"', type: SEQ,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: SEQ,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.04, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: SEQ,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PLAYHEAD = [
  { id: 'line', name: 'Line', how: 'as it plays', what: 'a thin line marks the step, in place of the column', type: SEQ, ...set('playheadStyle', 'line') },
  { id: 'glide', name: 'Glide', how: 'as it plays', what: 'the playhead slides to the next step instead of jumping', type: SEQ, ...set('glide') },
  { id: 'comet', name: 'Comet', how: 'as it plays', what: 'the steps just played fade out behind the playhead', type: SEQ, ...set('comet') },
  { id: 'ring', name: 'Ring', how: 'as it plays', what: 'an outline round each cell of the step it is on', type: SEQ, ...set('playheadStyle', 'ring') },
];

const TRIGGER = [
  { id: 'flash', name: 'Flash', how: 'a step plays', what: 'its lit cells flash white and fade', type: SEQ, ...set('trigger', 'flash') },
  { id: 'pop', name: 'Pop', how: 'a step plays', what: 'its lit cells pop out and settle back', type: SEQ, ...set('trigger', 'pop') },
  { id: 'ripple', name: 'Ripple', how: 'a step plays', what: 'a ring spreads out from each lit cell', type: SEQ, ...set('trigger', 'ripple') },
  { id: 'decay', name: 'Decay', how: 'a step plays', what: 'its lit cells light up and fade over the note\'s length', type: SEQ, ...set('trigger', 'decay') },
  { id: 'row-light', name: 'Row light', how: 'a step plays', what: 'the name of each row that plays lights in its colour', type: SEQ, ...set('rowLight') },
];

const GRID = [
  { id: 'beat-flash', name: 'Beat flash', how: 'a beat comes', what: 'the beat lines flash as the playhead reaches them', type: SEQ, ...set('beatFlash') },
  { id: 'downbeat', name: 'Downbeat', how: 'it comes round', what: 'step one is marked, and glows as the pattern comes round', type: SEQ, ...set('downbeat') },
  { id: 'cycle-sweep', name: 'Cycle sweep', how: 'it comes round', what: 'a wash sweeps across the grid as the pattern starts again', type: SEQ, ...set('cycleSweep') },
  { id: 'velocity-height', name: 'Velocity as height', how: 'always', what: 'each lit cell is as tall as it is hard, not fainter', type: SEQ, ...set('velocityHeight') },
];

const WORDS = [
  { id: 'step-count', name: 'Step count', how: 'as it plays', what: 'the step it is on, of how many, above the names', type: SEQ, ...set('stepCount') },
  { id: 'notes-thrown', name: 'Notes thrown', how: 'a step plays', what: 'the notes it plays thrown up from their cells', type: SEQ, ...set('notesThrown') },
  { id: 'bar-and-beat', name: 'Bar and beat', how: 'as it plays', what: 'bar, beat and step, as a DAW counts them', type: SEQ, ...set('barBeat') },
];

const EDIT = [
  { id: 'step-pop', name: 'Step pop', how: 'a step switched', what: 'a step pops as you switch it on, and shrinks away as you switch it off', type: SEQ, ...set('stepPop') },
  { id: 'paint-trail', name: 'Paint trail', how: 'a drag across steps', what: 'the steps you paint across stay outlined a moment', type: SEQ, ...set('paintTrail') },
];

const DEMO = [
  { id: 'run', name: 'Run', how: 'in Preview', what: 'walks its own pattern by itself, drawn and never sent; never in a plug-in', type: SEQ, ...set('demo') },
];

export const STEP_SEQUENCER_PRESETS = buildComponentPresets({
  component: 'Step Sequencer',
  prefix: 'stepseq',
  groups: STEP_SEQUENCER_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, playhead: PLAYHEAD, trigger: TRIGGER, grid: GRID, words: WORDS, edit: EDIT, demo: DEMO },
});
