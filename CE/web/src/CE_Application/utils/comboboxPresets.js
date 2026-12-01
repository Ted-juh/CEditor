/**
 * comboboxPresets.js — the Combobox's built-in presets: the Components showcase's thirty-seventh part
 * (docs/design/component-presets.md, The Combobox), after the Label, in the library under Combobox.
 *
 * A combobox shows one option and opens a list of the rest. So:
 *
 *   Phase 1, what plays today: Attention, the whole box; Choose, the shown option swapped as the choice
 *   changes (Roll, Push, Crossfade, Decode: the text engine, utils/textEffects.js).
 *   Phase 2, drawn, its own (utils/comboboxMotion.js): Open (the arrow turned over, the list dropping open,
 *   the highlight gliding, a flash as a choice lands), Place (a dot for each option, the count) and Demo
 *   (Step, Jump: an option chosen now and then in Preview, never sent).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, comboboxRefuses): the dots on more
 * options than can be dotted; a Demo on fewer than two.
 *
 * Ids `ce:combobox:<name>`, applied linked and carried by the panel as any other. Open, Place and Demo are
 * settings of the Combobox section. Nothing in any of them is sent: what is sent is the choice a hand makes.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, words, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const COMBOBOX_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole box' },
  { id: 'choose', label: 'Choose', note: 'the shown option swapped as the choice changes' },
  { id: 'open', label: 'Open', note: 'the list opening, and a choice landing' },
  { id: 'place', label: 'Place', note: 'where the choice is among the options' },
  { id: 'demo', label: 'Demo', note: 'an option chosen in Preview: never sent; a hand takes over' },
]);

const COMBOBOX = 'Combobox';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const CHANGED = { type: 'textChange', from: ['*'], to: ['*'] };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Combobox.${key}`, value])));
/** A text effect on the shown option. */
const onWords = (name, trigger, effect, way, effectSettings, extra = {}) => ({ ...words(name, trigger, '', effect, way, effectSettings, extra), targets: [{ path: 'Text' }] });
const swap = (effect, effectSettings) => ({
  wordsIn: onWords('wordsIn', CHANGED, effect, 'in', effectSettings),
  wordsOut: onWords('wordsOut', CHANGED, effect, 'out', effectSettings),
});

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: COMBOBOX,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.05 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: COMBOBOX,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "choose here"', type: COMBOBOX,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: COMBOBOX,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: COMBOBOX,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.05 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const CHOOSE = [
  {
    id: 'roll', name: 'Roll', how: 'choice changes', what: 'the old option rolls up and away as the new rolls in', type: COMBOBOX,
    animations: swap('roll', { split: 'whole', order: 'forward', stagger: 0, duration: 300, direction: 'up' }),
  },
  {
    id: 'push', name: 'Push', how: 'choice changes', what: 'the new option pushes the old one out to the right', type: COMBOBOX,
    animations: swap('push', { split: 'whole', order: 'forward', stagger: 0, duration: 320, direction: 'right' }),
  },
  {
    id: 'crossfade', name: 'Crossfade', how: 'choice changes', what: 'the old option fades as the new one fades in', type: COMBOBOX,
    animations: swap('crossfade', { split: 'whole', order: 'forward', stagger: 0, duration: 360 }),
  },
  {
    id: 'decode', name: 'Decode', how: 'choice changes', what: 'the new option decodes through glyphs', type: COMBOBOX,
    animations: {
      wordsIn: onWords('wordsIn', CHANGED, 'reel', 'in', { split: 'letter', order: 'forward', stagger: 45, duration: 600, spins: 6, glyphs: 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#%&*+=?' }),
    },
  },
];

const OPEN = [
  { id: 'arrow-turn', name: 'Arrow turn', how: 'list opens', what: 'the arrow turned over while the list is open', type: COMBOBOX, ...set({ arrowTurn: true }) },
  { id: 'drop', name: 'Drop', how: 'list opens', what: 'the list drops open, its rows one after another', type: COMBOBOX, ...set({ listDrop: true }) },
  { id: 'glide', name: 'Glide', how: 'list open', what: 'the highlight glides from row to row', type: COMBOBOX, ...set({ highlightGlide: true }) },
  { id: 'pick-flash', name: 'Pick flash', how: 'choice lands', what: 'the box flashes as a choice lands', type: COMBOBOX, ...set({ pickFlash: true }) },
];

const PLACE = [
  { id: 'dots', name: 'Dots', how: 'always', what: 'a dot for each option along the foot, the chosen lit', type: COMBOBOX, ...set({ optionDots: true }) },
  { id: 'count', name: 'Count', how: 'always', what: 'the choice\'s place among the options, 3/8', type: COMBOBOX, ...set({ optionCount: true }) },
];

const DEMO = [
  { id: 'step', name: 'Step', how: 'in Preview', what: 'the next option chosen now and then, round again', type: COMBOBOX, ...set({ demo: 'step' }) },
  { id: 'jump', name: 'Jump', how: 'in Preview', what: 'any other option chosen now and then', type: COMBOBOX, ...set({ demo: 'jump' }) },
];

export const COMBOBOX_PRESETS = buildComponentPresets({
  component: 'Combobox',
  prefix: 'combobox',
  groups: COMBOBOX_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, choose: CHOOSE, open: OPEN, place: PLACE, demo: DEMO },
});
