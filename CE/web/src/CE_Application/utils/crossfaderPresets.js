/**
 * crossfaderPresets.js — the Crossfader's built-in presets: the Components showcase's fourteenth part
 * (docs/design/component-presets.md, The Crossfader), after the Drum Pads, in the library under
 * Crossfader.
 *
 *   Phase 1, what plays today: Attention, the whole fader.
 *   Phase 2, drawn from where the handle is and what it did (utils/crossfaderMotion.js): Handle,
 *   Blend, Words, and Demo (the handle moves by itself in Preview).
 *
 * Refused with the reason where the fader cannot show one (animationPresetModel.js,
 * crossfaderRefuses): a snap wants a centre detent, a settle a spring, and what plays under the hand a
 * hand that may move it or a Demo that moves it.
 *
 * Ids `ce:crossfader:<name>`, applied linked and carried by the panel as any other. All but Attention
 * are settings: how the fader draws, not an animation laid over it. Nothing in any of them is sent:
 * the Demo moves the drawn handle, never the mix its ports send.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const CROSSFADER_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole fader' },
  { id: 'handle', label: 'Handle', note: 'the handle itself, under the hand and at rest' },
  { id: 'blend', label: 'Blend', note: 'light that shows how much of each side is heard' },
  { id: 'words', label: 'Words', note: 'the blend, in the words a mixer uses' },
  { id: 'demo', label: 'Demo', note: 'it moves by itself in Preview: drawn, never sent; a hand takes over' },
]);

const FADER = 'Crossfader';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Crossfader.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: FADER,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.05 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: FADER,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "fade over"', type: FADER,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: FADER,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.06, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: FADER,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.06 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const HANDLE = [
  { id: 'lift', name: 'Lift', how: 'under the hand', what: 'the handle grows a little while it is held', type: FADER, ...set({ lift: true }) },
  { id: 'detent-snap', name: 'Detent snap', how: 'at the centre', what: 'a tick of light as it passes the centre detent', type: FADER, ...set({ detentSnap: true }) },
  { id: 'settle', name: 'Settle', how: 'let go', what: 'the handle shudders as it springs back to rest', type: FADER, ...set({ settle: true }) },
  { id: 'scratch-trail', name: 'Scratch trail', how: 'as it moves', what: 'ghosts of the handle where it just was', type: FADER, ...set({ scratchTrail: true }) },
];

const BLEND = [
  { id: 'side-glow', name: 'Side glow', how: 'as it moves', what: 'each end lit by how much of its side is heard', type: FADER, ...set({ sideGlow: true }) },
  { id: 'gain-meters', name: 'Gain meters', how: 'as it moves', what: 'a bar for each side\'s gain under the curve', type: FADER, ...set({ showGains: true }) },
  { id: 'blend-wash', name: 'Blend wash', how: 'as it moves', what: 'the two sides\' colours across it, as they mix', type: FADER, ...set({ blendWash: true }) },
  { id: 'cut-flash', name: 'Cut flash', how: 'at an end', what: 'a flash at an end as the handle slams into it', type: FADER, ...set({ cutFlash: true }) },
];

const WORDS = [
  { id: 'percent', name: 'Percent', how: 'as it moves', what: 'how much of each side, out of a hundred', type: FADER, ...set({ readout: 'percent' }) },
  { id: 'decibels', name: 'Decibels', how: 'as it moves', what: 'each side\'s gain in decibels, under its curve', type: FADER, ...set({ readout: 'decibels' }) },
  { id: 'side-thrown', name: 'Side thrown', how: 'at an end', what: 'a side\'s name thrown up as it is cut to', type: FADER, ...set({ sideThrown: true }) },
];

const DEMO = [
  { id: 'sweep', name: 'Sweep', how: 'in Preview', what: 'all the way over and back; never in a plug-in', type: FADER, ...set({ demo: 'sweep' }) },
  { id: 'cuts', name: 'Cuts', how: 'in Preview', what: 'cut in time between the ends; never in a plug-in', type: FADER, ...set({ demo: 'cuts' }) },
  { id: 'drift', name: 'Drift', how: 'in Preview', what: 'a slow wander about the centre; never in a plug-in', type: FADER, ...set({ demo: 'drift' }) },
];

export const CROSSFADER_PRESETS = buildComponentPresets({
  component: 'Crossfader',
  prefix: 'crossfader',
  groups: CROSSFADER_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, handle: HANDLE, blend: BLEND, words: WORDS, demo: DEMO },
});
