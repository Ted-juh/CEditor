/**
 * setlistPresets.js — the Setlist's built-in presets: the Components showcase's twenty-ninth part
 * (docs/design/component-presets.md, The Setlist), after the Phrase, in the library under Setlist.
 *
 *   Phase 1, what plays today: Attention, the whole list.
 *   Phase 2, drawn from its scenes as they change (utils/setlistMotion.js): Change, Ahead, and Demo (the
 *   setlist moved by itself in Preview).
 *
 * Refused with the reason where the setlist cannot show one (animationPresetModel.js, setlistRefuses): what
 * plays as the scene changes wants two scenes and something to change them (a hand, the pedal, a Demo);
 * the lamp and the progress want the header; up next wants a scene after this one; the tempo's beat wants
 * a scene with a tempo.
 *
 * Ids `ce:setlist:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo moves the setlist drawn, never a scene recalled.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const SETLIST_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole list' },
  { id: 'change', label: 'Change', note: 'the moment one scene gives way to the next' },
  { id: 'ahead', label: 'Ahead', note: 'where the set is, and what comes next' },
  { id: 'demo', label: 'Demo', note: 'the setlist moved by itself in Preview: never recalled; a hand takes over' },
]);

const SETLIST = 'Setlist';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Setlist.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: SETLIST,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: SETLIST,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "next song here"', type: SETLIST,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: SETLIST,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: SETLIST,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const CHANGE = [
  { id: 'slide', name: 'Slide', how: 'a new scene', what: 'the highlight sliding to the new scene', type: SETLIST, ...set({ slide: true }) },
  { id: 'flash', name: 'Flash', how: 'a new scene', what: 'the new scene flashing as it is called', type: SETLIST, ...set({ changeFlash: true }) },
  { id: 'name-thrown', name: 'Name thrown', how: 'a new scene', what: 'the new scene\'s name thrown up', type: SETLIST, ...set({ nameThrown: true }) },
  { id: 'lamp', name: 'Lamp', how: 'a new scene', what: 'the header\'s lamp flaring at each change', type: SETLIST, ...set({ changeLamp: true }) },
];

const AHEAD = [
  { id: 'up-next', name: 'Up next', how: 'always', what: 'the scene after this one lit, pulsing', type: SETLIST, ...set({ upNext: true }) },
  { id: 'progress', name: 'Progress', how: 'always', what: 'a bar of how far through the set', type: SETLIST, ...set({ progress: true }) },
  { id: 'tempo-pulse', name: 'Tempo pulse', how: 'always', what: 'a dot beating at the scene\'s tempo', type: SETLIST, ...set({ tempoPulse: true }) },
];

const DEMO = [
  { id: 'step', name: 'Step', how: 'in Preview', what: 'a foot on the pedal steps the set; drawn', type: SETLIST, ...set({ demo: 'step' }) },
  { id: 'jump', name: 'Jump', how: 'in Preview', what: 'a hand picks scenes here and there; drawn', type: SETLIST, ...set({ demo: 'jump' }) },
];

export const SETLIST_PRESETS = buildComponentPresets({
  component: 'Setlist',
  prefix: 'setlist',
  groups: SETLIST_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, change: CHANGE, ahead: AHEAD, demo: DEMO },
});
