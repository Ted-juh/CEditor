/**
 * envelopePresets.js — the Envelope's built-in presets: the Components showcase's ninth part
 * (docs/design/component-presets.md, The Envelope), after the Pixel Display, in the library under
 * Envelope.
 *
 *   Phase 1, what plays today: Attention, the whole envelope.
 *   Phase 2, with the sound it describes (utils/envelopeMotion.js): Play (it runs itself on notes,
 *   or a demo in Preview), Trace (how its playhead looks), Stages (the stage playing shown), Shape
 *   (as its shape changes and as the panel opens), Edit (under the hand).
 *
 * Ids `ce:envelope:<name>`, applied linked and carried by the panel as any other. All but Attention
 * are settings, as the LCD's are: how the envelope draws and runs, not an animation laid over it.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const ENVELOPE_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole envelope' },
  { id: 'play', label: 'Play', note: 'the envelope runs itself as notes are played: drawn, never sent' },
  { id: 'trace', label: 'Trace', note: 'how its playhead looks as it runs' },
  { id: 'stages', label: 'Stages', note: 'the stage it is in, shown as it comes' },
  { id: 'shape', label: 'Shape', note: 'as its shape changes, and as the panel opens' },
  { id: 'edit', label: 'Edit', note: 'under the hand, as a point is dragged' },
]);

const ENVELOPE = 'Envelope';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: ENVELOPE,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.03 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: ENVELOPE,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "shape this"', type: ENVELOPE,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: ENVELOPE,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.04, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: ENVELOPE,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PLAY = [
  { id: 'run-on-notes', name: 'Run on notes', how: 'a note played', what: 'runs to sustain, waits there while the note is held, releases as it ends', type: ENVELOPE, ...settings({ 'Envelope.playOn': 'notes', 'Envelope.showPlayhead': true }) },
  { id: 'demo', name: 'Demo', how: 'in Preview', what: 'plays notes of its own, a long one and a short one; never in a plug-in', type: ENVELOPE, ...settings({ 'Envelope.demo': true, 'Envelope.showPlayhead': true }) },
  { id: 'loop-while-held', name: 'Loop while held', how: 'a note held', what: 'while a note is held the playhead loops its stretch of the curve, then releases', type: ENVELOPE, ...settings({ 'Envelope.playOn': 'notes', 'Envelope.holdMode': 'loop', 'Envelope.showPlayhead': true }) },
  { id: 'legato', name: 'Legato', how: 'notes overlapping', what: 'a note played while another is held carries on rather than starting again', type: ENVELOPE, ...settings({ 'Envelope.playOn': 'notes', 'Envelope.legato': true, 'Envelope.showPlayhead': true }) },
];

const TRACE = [
  { id: 'comet', name: 'Comet', how: 'as it runs', what: 'the playhead leaves a fading tail along the curve', type: ENVELOPE, ...settings({ 'Envelope.trace': 'comet' }) },
  { id: 'glow-dot', name: 'Glow dot', how: 'as it runs', what: 'the playhead glows with a soft light', type: ENVELOPE, ...settings({ 'Envelope.trace': 'glow' }) },
  { id: 'level-lines', name: 'Level lines', how: 'as it runs', what: 'guides from the playhead to both axes, its level beside them', type: ENVELOPE, ...settings({ 'Envelope.levelLines': true }) },
  { id: 'sweep-fill', name: 'Sweep fill', how: 'as it runs', what: 'the fill under the curve lights up to the playhead', type: ENVELOPE, ...settings({ 'Envelope.sweepFill': true }) },
];

const STAGES = [
  { id: 'light-the-stage', name: 'Light the stage', how: 'as it runs', what: 'the segment playing lights up', type: ENVELOPE, ...settings({ 'Envelope.lightStage': true }) },
  { id: 'point-pulse', name: 'Point pulse', how: 'a point passed', what: 'each point pulses as the playhead passes it', type: ENVELOPE, ...settings({ 'Envelope.pointPulse': true }) },
  { id: 'sustain-breath', name: 'Sustain breath', how: 'a note held', what: 'the sustain line breathes while the note waits there', type: ENVELOPE, ...settings({ 'Envelope.sustainBreath': true }) },
  { id: 'stage-names', name: 'Stage names', how: 'a stage begins', what: 'ATTACK, DECAY, SUSTAIN, RELEASE thrown from their point', type: ENVELOPE, ...settings({ 'Envelope.stageNames': true }) },
];

const SHAPE = [
  { id: 'morph', name: 'Morph', how: 'its shape changes', what: 'a new shape is eased into, not jumped to', type: ENVELOPE, ...settings({ 'Envelope.morphMs': 280 }) },
  { id: 'ghost', name: 'Ghost', how: 'its shape changes', what: 'the old shape stays faintly, then fades', type: ENVELOPE, ...settings({ 'Envelope.ghost': true }) },
  { id: 'draw-on', name: 'Draw on', how: 'panel opens', what: 'the curve draws itself left to right, the fill coming up under it', type: ENVELOPE, ...settings({ 'Envelope.drawOn': true }) },
  { id: 'points-in', name: 'Points in', how: 'panel opens', what: 'its points pop in one after another', type: ENVELOPE, ...settings({ 'Envelope.pointsIn': true }) },
];

const EDIT = [
  { id: 'grow-under-hand', name: 'Grow under hand', how: 'a point pointed at', what: 'the point under the pointer grows, and more while it is dragged', type: ENVELOPE, ...settings({ 'Envelope.growHand': true }) },
  { id: 'drag-readout', name: 'Drag readout', how: 'a point dragged', what: 'its time and level beside it as it moves', type: ENVELOPE, ...settings({ 'Envelope.dragReadout': true }) },
  { id: 'guides', name: 'Guides', how: 'a point dragged', what: 'lines from it to both axes as it moves', type: ENVELOPE, ...settings({ 'Envelope.dragGuides': true }) },
];

export const ENVELOPE_PRESETS = buildComponentPresets({
  component: 'Envelope',
  prefix: 'envelope',
  groups: ENVELOPE_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, play: PLAY, trace: TRACE, stages: STAGES, shape: SHAPE, edit: EDIT },
});
