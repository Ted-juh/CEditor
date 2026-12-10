/**
 * scrollPresets.js — the Scroll area's built-in presets: the Components showcase's forty-fifth part
 * (docs/design/component-presets.md, The Scroll area), after the Tab container, in the library under Scroll
 * area.
 *
 * A Scroll area is a window on more than fits: a long list of patches, a mixer wider than the panel. So:
 *
 *   Phase 1, what plays today: Attention, the whole area.
 *   Phase 2, drawn, its own (utils/scrollMotion.js): Content (gliding, springing back, fading at an edge),
 *   Bar (the thumb lit, how far, a chevron) and Demo (Browse, Drift: the content moved in Preview only).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, scrollRefuses): anything but
 * Attention on an area whose content all fits; the thumb's light with no scrollbar.
 *
 * Ids `ce:scroll-area:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings of the ScrollArea section. Only the wheel, the bar or a binding moves the position sent.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const SCROLL_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole area' },
  { id: 'content', label: 'Content', note: 'what it holds as it scrolls: gliding, springing, fading' },
  { id: 'bar', label: 'Bar', note: 'where it is: the thumb lit, how far, a chevron' },
  { id: 'demo', label: 'Demo', note: 'the content moved by itself, in Preview only' },
]);

const SCROLL = 'ScrollArea';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`ScrollArea.${key}`, value])));

// An area is large: it swells and jumps less than a control does.
const ATTENTION = [
  { id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: SCROLL,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.03 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: SCROLL,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) } },
  { id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "look here"', type: SCROLL,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -6 }, { at: 0.55, y: 0 }, { at: 0.75, y: -2 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) } },
  { id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: SCROLL,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.6, opacity: 0 }, { at: 0.6, scale: 1.02, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) } },
  { id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: SCROLL,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.03 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) } },
];

const CONTENT = [
  { id: 'glide', name: 'Glide', how: 'as it scrolls', what: 'the content gliding where the wheel takes it', type: SCROLL, ...set({ glide: true }) },
  { id: 'spring', name: 'Spring', how: 'at an end', what: 'giving a little past an end, and springing back', type: SCROLL, ...set({ bounce: true }) },
  { id: 'fade', name: 'Fade', how: 'always', what: 'the content fading at an edge with more past it', type: SCROLL, ...set({ edgeFade: true }) },
];

const BAR = [
  { id: 'light', name: 'Light', how: 'as it scrolls', what: 'the thumb lit while it scrolls', type: SCROLL, ...set({ thumbGlow: true }) },
  { id: 'readout', name: 'Readout', how: 'as it scrolls', what: 'how far it has got, in the corner', type: SCROLL, ...set({ readout: true }) },
  { id: 'hint', name: 'Hint', how: 'until scrolled', what: 'a chevron saying there is more', type: SCROLL, ...set({ hint: true }) },
];

const DEMO = [
  { id: 'browse', name: 'Browse', how: 'in Preview', what: 'a view at a time down, and back up', type: SCROLL, ...set({ demo: 'browse' }) },
  { id: 'drift', name: 'Drift', how: 'in Preview', what: 'slowly end to end and back', type: SCROLL, ...set({ demo: 'drift' }) },
];

export const SCROLL_PRESETS = buildComponentPresets({
  component: 'Scroll area',
  prefix: 'scroll-area',
  groups: SCROLL_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, content: CONTENT, bar: BAR, demo: DEMO },
});
