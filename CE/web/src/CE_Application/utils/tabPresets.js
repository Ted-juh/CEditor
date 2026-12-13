/**
 * tabPresets.js — the Tab container's built-in presets: the Components showcase's forty-fourth part
 * (docs/design/component-presets.md, The Tab container), after the Shape, in the library under Tab container.
 *
 * A Tab container is pages and a strip to switch between them: a synth's Osc / Filter / Amp, a bank of
 * scenes. So:
 *
 *   Phase 1, what plays today: Attention, the whole container.
 *   Phase 2, drawn, its own (utils/tabMotion.js): Strip (a bar sliding to the tab, a flash, a ring), Page
 *   (sliding in, fading in, its name thrown, dots) and Demo (Tour: the pages in turn, in Preview only).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, tabRefuses): anything on a
 * container with one page; what plays on the strip where the strip is hidden; the sliding bar on a strip
 * that is one button stepping through the pages.
 *
 * Ids `ce:tab-container:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings of the TabContainer section. Only a hand on a tab (or a binding) changes the page sent.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const TAB_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole container' },
  { id: 'strip', label: 'Strip', note: 'the tabs: a bar sliding, a flash, a ring' },
  { id: 'page', label: 'Page', note: 'the page as it changes: sliding in, fading in, named, counted' },
  { id: 'demo', label: 'Demo', note: 'the pages in turn, in Preview only' },
]);

const TAB = 'TabContainer';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`TabContainer.${key}`, value])));

// A container is large: it swells and jumps less than a control does.
const ATTENTION = [
  { id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: TAB,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.03 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: TAB,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "look here"', type: TAB,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -6 }, { at: 0.55, y: 0 }, { at: 0.75, y: -2 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) } },
  { id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: TAB,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.6, opacity: 0 }, { at: 0.6, scale: 1.02, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) } },
  { id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: TAB,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.03 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) } },
];

const STRIP = [
  { id: 'slide', name: 'Slide', how: 'a page changes', what: 'a bar sliding along the strip to the tab showing', type: TAB, ...set({ indicator: true }) },
  { id: 'flash', name: 'Flash', how: 'a page changes', what: 'the new tab flashing', type: TAB, ...set({ tabFlash: true }) },
  { id: 'ring', name: 'Ring', how: 'a page changes', what: 'a ring spreading from the new tab', type: TAB, ...set({ tabRipple: true }) },
];

const PAGE = [
  { id: 'slide-in', name: 'Slide in', how: 'a page changes', what: 'the page sliding in from the side it went', type: TAB, ...set({ pageSlide: true }) },
  { id: 'fade-in', name: 'Fade in', how: 'a page changes', what: 'the page fading in', type: TAB, ...set({ pageFade: true }) },
  { id: 'name', name: 'Name', how: 'a page changes', what: "the page's name thrown up over it", type: TAB, ...set({ nameThrown: true }) },
  { id: 'dots', name: 'Dots', how: 'always', what: 'a dot per page along its foot, the one showing drawn long', type: TAB, ...set({ pageDots: true }) },
];

const DEMO = [
  { id: 'tour', name: 'Tour', how: 'in Preview', what: 'the pages in turn, drawn, never sent', type: TAB, ...set({ demo: 'tour' }) },
];

export const TAB_PRESETS = buildComponentPresets({
  component: 'Tab container',
  prefix: 'tab-container',
  groups: TAB_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, strip: STRIP, page: PAGE, demo: DEMO },
});
