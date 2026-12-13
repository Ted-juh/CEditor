/**
 * menuBarPresets.js — the Menu Bar's built-in presets: the Components showcase's forty-eighth part
 * (docs/design/component-presets.md, The Menu Bar), after the Group and the Container, in the library under
 * Menu Bar.
 *
 * A Menu Bar is a strip of titles, each dropping a menu: File / Edit / View on a panel that is an app, or a
 * synth's Patch / MIDI / Help. So:
 *
 *   Phase 1, what plays today: Attention, the whole bar.
 *   Phase 2, drawn, its own (utils/menuBarMotion.js): Title (a line sliding to the title lit, a flash, a ring)
 *   and Demo (Tour: the titles lit in turn, in Preview only).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, menuBarRefuses): anything on a bar
 * with no title that can be picked; the Tour on one with only one; the sliding line where the lit title is
 * already underlined.
 *
 * Ids `ce:menu-bar:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings of the MenuBar section. Only a hand or a key on the bar opens a menu.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const MENU_BAR_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole bar' },
  { id: 'title', label: 'Title', note: 'the titles: a line sliding to the one lit, a flash, a ring' },
  { id: 'demo', label: 'Demo', note: 'the titles lit in turn, in Preview only' },
]);

const BAR = 'MenuBar';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`MenuBar.${key}`, value])));

// A bar is long and low: it swells less than a control does, and a jump is a few pixels.
const ATTENTION = [
  { id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: BAR,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.02 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: BAR,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "look here"', type: BAR,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -4 }, { at: 0.55, y: 0 }, { at: 0.75, y: -1.5 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) } },
  { id: 'drop-in', name: 'Drop in', how: 'panel opens', what: 'drops into place from above as the panel opens', type: BAR,
    animations: { dropIn: keyframes('dropIn', ONCE_OPEN, '', [{ at: 0, y: -18, opacity: 0 }, { at: 0.65, y: 2, opacity: 1 }, { at: 1, y: 0, opacity: 1 }], 520, { easing: 'outQuad' }) } },
  { id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: BAR,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.02 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) } },
];

const TITLE = [
  { id: 'slide', name: 'Slide', how: 'a title is lit', what: 'a line sliding along the bar to the title lit', type: BAR, ...set({ indicator: true }) },
  { id: 'flash', name: 'Flash', how: 'a menu opens', what: 'the title whose menu opens flashing', type: BAR, ...set({ titleFlash: true }) },
  { id: 'ring', name: 'Ring', how: 'a menu opens', what: 'a ring spreading from the title opened', type: BAR, ...set({ titleRipple: true }) },
];

const DEMO = [
  { id: 'tour', name: 'Tour', how: 'in Preview', what: 'the titles lit in turn, drawn, never opened', type: BAR, ...set({ demo: 'tour' }) },
];

export const MENU_BAR_PRESETS = buildComponentPresets({
  component: 'Menu Bar',
  prefix: 'menu-bar',
  groups: MENU_BAR_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, title: TITLE, demo: DEMO },
});
