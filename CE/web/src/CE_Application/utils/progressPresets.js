/**
 * progressPresets.js — the Progress bar's built-in presets: the Components showcase's forty-second part
 * (docs/design/component-presets.md, The Progress bar), after the Range, in the library under Progress bar.
 *
 * A progress bar is the meter's engine laid across, telling how far something has got. So:
 *
 *   Phase 1, what plays today: Attention, the whole bar.
 *   Phase 2, drawn, its own (utils/progressMotion.js): Fill (stripes, a shimmer), Done (a flash as it
 *   fills, marks at the quarters, the percentage) and Demo (Load, Stages: the bar filled in Preview, as a
 *   meter's test signal is, never in a plug-in).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, progressRefuses): the percentage
 * on a bar that stands up; a Demo on a bar that shows a control's value.
 *
 * Ids `ce:progress:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings of the Progress section. A Progress bar sends nothing.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const PROGRESS_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole bar' },
  { id: 'fill', label: 'Fill', note: 'the fill itself, busy while it goes' },
  { id: 'done', label: 'Done', note: 'how far it has got, and getting there' },
  { id: 'demo', label: 'Demo', note: 'the bar filled in Preview: a value given to it takes over' },
]);

const PROGRESS = 'ProgressBar';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Progress.${key}`, value])));

const ATTENTION = [
  { id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: PROGRESS,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: PROGRESS,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "watch this"', type: PROGRESS,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) } },
  { id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: PROGRESS,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.04, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) } },
  { id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: PROGRESS,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) } },
];

const FILL = [
  { id: 'stripes', name: 'Stripes', how: 'always', what: 'stripes running along the fill', type: PROGRESS, ...set({ stripes: true }) },
  { id: 'shimmer', name: 'Shimmer', how: 'always', what: 'a light sweeping along the fill now and then', type: PROGRESS, ...set({ shimmer: true }) },
];

const DONE = [
  { id: 'done-flash', name: 'Done flash', how: 'fills', what: 'the bar flashes as it fills', type: PROGRESS, ...set({ doneFlash: true }) },
  { id: 'marks', name: 'Marks', how: 'always', what: 'a mark at each quarter, lit as the fill passes', type: PROGRESS, ...set({ milestones: true }) },
  { id: 'percent', name: 'Percent', how: 'always', what: 'the percentage riding at the fill\'s end', type: PROGRESS, ...set({ percent: true }) },
];

const DEMO = [
  { id: 'load', name: 'Load', how: 'in Preview', what: 'loading by itself, unevenly, and again', type: PROGRESS, ...set({ demo: 'load' }) },
  { id: 'stages', name: 'Stages', how: 'in Preview', what: 'a quarter at a time, and again', type: PROGRESS, ...set({ demo: 'stages' }) },
];

export const PROGRESS_PRESETS = buildComponentPresets({
  component: 'Progress bar',
  prefix: 'progress',
  groups: PROGRESS_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, fill: FILL, done: DONE, demo: DEMO },
});
