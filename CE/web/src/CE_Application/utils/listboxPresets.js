/**
 * listboxPresets.js — the Listbox's built-in presets: the Components showcase's thirty-eighth part
 * (docs/design/component-presets.md, The Listbox), after the Combobox, in the library under Listbox.
 *
 * A listbox is a list that stays open, picked from in place. So:
 *
 *   Phase 1, what plays today: Attention, the whole list; Hover (Glow, Slide, Scale, Icon: its own hover
 *   animation on the row under the pointer); Select's Glide and Smooth scroll, and Rows' Fade edges (its own
 *   settings).
 *   Phase 2, drawn, its own (utils/listboxMotion.js): Select's Pick flash and Pick pulse, Rows' Cascade, and
 *   Demo (Browse, Jump: the highlight and a pick moved in Preview, never sent).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, listboxRefuses): what plays under
 * the pointer on a list that highlights no row there; the Icon reveal on rows with no icons; one picked row
 * moved on a list that picks several.
 *
 * Ids `ce:listbox:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings of the Listbox section. Nothing in any of them is sent: what is sent is a pick a hand makes.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const LISTBOX_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole list' },
  { id: 'hover', label: 'Hover', note: 'the row under the pointer' },
  { id: 'select', label: 'Select', note: 'the picked row, and getting to it' },
  { id: 'rows', label: 'Rows', note: 'the rows arriving, and the list going on' },
  { id: 'demo', label: 'Demo', note: 'the list browsed in Preview: never sent; a hand takes over' },
]);

const LISTBOX = 'Listbox';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Listbox.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: LISTBOX,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.03 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: LISTBOX,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "pick here"', type: LISTBOX,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: LISTBOX,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.03, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: LISTBOX,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.03 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const HOVER = [
  { id: 'glow', name: 'Glow', how: 'hover', what: 'the row under the pointer outlined in light', type: LISTBOX, ...set({ hoverAnim: 'glow' }) },
  { id: 'slide', name: 'Slide', how: 'hover', what: 'the row under the pointer nudged along', type: LISTBOX, ...set({ hoverAnim: 'slide' }) },
  { id: 'scale', name: 'Scale', how: 'hover', what: 'the row under the pointer grown a little', type: LISTBOX, ...set({ hoverAnim: 'scale' }) },
  { id: 'icon', name: 'Icon', how: 'hover', what: 'each row\'s icon shown under the pointer', type: LISTBOX, ...set({ hoverAnim: 'icon' }) },
];

const SELECT = [
  { id: 'glide', name: 'Glide', how: 'pick', what: 'the selection bar slides to the new pick', type: LISTBOX, ...set({ selectionAnim: true }) },
  { id: 'smooth-scroll', name: 'Smooth scroll', how: 'pick', what: 'the list glides to the pick, not jumps', type: LISTBOX, ...set({ scrollMode: 'smooth' }) },
  { id: 'pick-flash', name: 'Pick flash', how: 'pick', what: 'the picked row flashes as the pick lands', type: LISTBOX, ...set({ pickFlash: true }) },
  { id: 'pick-pulse', name: 'Pick pulse', how: 'always', what: 'the picked row breathing while it is picked', type: LISTBOX, ...set({ pickPulse: true }) },
];

const ROWS = [
  { id: 'cascade', name: 'Cascade', how: 'panel opens', what: 'the rows arrive one after another', type: LISTBOX, ...set({ cascade: true }) },
  { id: 'fade-edges', name: 'Fade edges', how: 'always', what: 'the rows fade at the edges where the list goes on', type: LISTBOX, ...set({ fadeEdges: true }) },
];

const DEMO = [
  { id: 'browse', name: 'Browse', how: 'in Preview', what: 'the highlight walks the list, picking now and then', type: LISTBOX, ...set({ demo: 'browse' }) },
  { id: 'jump', name: 'Jump', how: 'in Preview', what: 'any other row picked now and then', type: LISTBOX, ...set({ demo: 'jump' }) },
];

export const LISTBOX_PRESETS = buildComponentPresets({
  component: 'Listbox',
  prefix: 'listbox',
  groups: LISTBOX_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, hover: HOVER, select: SELECT, rows: ROWS, demo: DEMO },
});
