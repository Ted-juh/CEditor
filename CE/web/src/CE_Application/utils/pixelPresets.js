/**
 * pixelPresets.js — the Pixel Display's built-in presets: the Components showcase's eighth part
 * (docs/design/component-presets.md, The Pixel Display), after the Keyboard, in the library under
 * Pixel Display.
 *
 *   Phase 1, what plays today: Attention, the whole display; Screens, its own layer; Pages, the
 *   fade and the slide it had.
 *   Phase 2, in the dots (utils/pixelEffects.js): Power, Change, the rest of Pages, Every element,
 *   Phosphor and Backlight, its Screen effects.
 *
 * Ids `ce:pixel:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings, as the LCD's are: how the screen behaves, not an animation laid over it.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const PIXEL_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole display' },
  { id: 'screens', label: 'Screens', note: 'its own layer of dots, behind its elements' },
  { id: 'power', label: 'Power', note: 'in the dots, as the panel opens' },
  { id: 'change', label: 'Change', note: 'in the characters that changed, as an element\'s words change' },
  { id: 'pages', label: 'Pages', note: 'as its page changes: a selector, an overlay, a script' },
  { id: 'elements', label: 'Every element', note: 'settings that reach every element at once' },
  { id: 'phosphor', label: 'Phosphor', note: 'how its dots glow and go out' },
  { id: 'backlight', label: 'Backlight', note: 'dimmed for want of anything new, flashed by a message' },
]);

const PIXEL = 'PixelDisplay';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: PIXEL,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.03 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: PIXEL,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "read this"', type: PIXEL,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: PIXEL,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.04, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: PIXEL,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const screen = (preset, colour = false) => settings({ 'Pixel.animMode': 'preset', 'Pixel.animPreset': preset, 'Pixel.animSpeed': 1, 'Pixel.animColour': colour });
const SCREENS = [
  { id: 'wave', name: 'Wave', how: 'always', what: 'a wave rolls across the dots', type: PIXEL, ...screen('wave') },
  { id: 'scanner', name: 'Scanner', how: 'always', what: 'a bar sweeps back and forth', type: PIXEL, ...screen('scanner') },
  { id: 'rain', name: 'Rain', how: 'always', what: 'dots fall down the screen', type: PIXEL, ...screen('rain') },
  { id: 'starfield', name: 'Starfield', how: 'always', what: 'stars stream past', type: PIXEL, ...screen('starfield') },
  { id: 'spinner', name: 'Spinner', how: 'always', what: 'a spinner turns, as a screen does while it waits', type: PIXEL, ...screen('spinner') },
  { id: 'plasma', name: 'Plasma', how: 'always', what: 'a plasma pattern swirls', type: PIXEL, ...screen('plasma') },
  { id: 'colour-plasma', name: 'Colour plasma', how: 'always', what: 'the plasma, its colour turning through the hues', type: PIXEL, ...screen('plasma', true) },
];

const POWER = [
  { id: 'power-on', name: 'Power on', how: 'panel opens', what: 'the backlight comes up, then the rows, the top ones first', type: PIXEL, ...settings({ 'Pixel.powerOn': 'fade' }) },
  { id: 'self-test', name: 'Self-test', how: 'panel opens', what: 'every dot lit a moment, as a screen tests itself', type: PIXEL, ...settings({ 'Pixel.powerOn': 'selftest' }) },
  { id: 'warm-up', name: 'Warm up', how: 'panel opens', what: 'dim to full over a second, as a VFD warms', type: PIXEL, ...settings({ 'Pixel.powerOn': 'warmup' }) },
  { id: 'crt-on', name: 'CRT on', how: 'panel opens', what: 'a line across the middle opens out to the screen, as a tube comes on', type: PIXEL, ...settings({ 'Pixel.powerOn': 'crt' }) },
  { id: 'boot-splash', name: 'Boot splash', how: 'panel opens', what: 'words of its own typed in and held, then the screen', type: PIXEL, ...settings({ 'Pixel.powerOn': 'splash' }) },
];

const CHANGE = [
  { id: 'roll', name: 'Roll', how: 'its words change', what: 'only the characters that changed roll up, a dot at a time', type: PIXEL, ...settings({ 'Pixel.changeEffect': 'roll' }) },
  { id: 'flash', name: 'Flash', how: 'its words change', what: 'what changed lights inverse a moment', type: PIXEL, ...settings({ 'Pixel.changeEffect': 'flash' }) },
  { id: 'type-over', name: 'Type over', how: 'its words change', what: 'what changed is typed again, left to right', type: PIXEL, ...settings({ 'Pixel.changeEffect': 'type' }) },
  { id: 'ghosting', name: 'Ghosting', how: 'its words change', what: 'the old dots fade away under the new', type: PIXEL, ...settings({ 'Pixel.changeEffect': 'ghost' }) },
  { id: 'decode', name: 'Decode', how: 'its words change', what: 'what changed scrambles and settles, character by character', type: PIXEL, ...settings({ 'Pixel.changeEffect': 'decode' }) },
  { id: 'dissolve', name: 'Dissolve', how: 'its words change', what: 'the changed dots turn over in a scattered order', type: PIXEL, ...settings({ 'Pixel.changeEffect': 'dissolve' }) },
];

const PAGES = [
  { id: 'fade', name: 'Fade', how: 'its page changes', what: 'the new page fades in', type: PIXEL, ...settings({ 'Pixel.layoutTransition': 'fade', 'Pixel.transitionMs': 250, 'Pixel.pageEffect': 'off' }) },
  { id: 'slide', name: 'Slide', how: 'its page changes', what: 'the new page fades in, sliding from the right', type: PIXEL, ...settings({ 'Pixel.layoutTransition': 'slide', 'Pixel.transitionMs': 250, 'Pixel.pageEffect': 'off' }) },
  { id: 'wipe', name: 'Wipe', how: 'its page changes', what: 'the new page comes in behind a line of dots, left to right', type: PIXEL, ...settings({ 'Pixel.pageEffect': 'wipe' }) },
  { id: 'blank', name: 'Blank', how: 'its page changes', what: 'a moment\'s blank between pages, as a clear', type: PIXEL, ...settings({ 'Pixel.pageEffect': 'blank' }) },
  { id: 'page-dissolve', name: 'Dissolve', how: 'its page changes', what: 'the dots change over in a scattered order', type: PIXEL, ...settings({ 'Pixel.pageEffect': 'dissolve' }) },
  { id: 'pixelate', name: 'Pixelate', how: 'its page changes', what: 'the old page breaks into blocks and the new one comes out of them', type: PIXEL, ...settings({ 'Pixel.pageEffect': 'pixelate' }) },
  { id: 'cascade', name: 'Cascade', how: 'its page changes', what: 'its elements come on one after another', type: PIXEL, ...settings({ 'Pixel.pageEffect': 'cascade' }) },
];

const ELEMENTS = [
  { id: 'marquee', name: 'Marquee', how: 'a line too long', what: 'every line too long for its box scrolls across it', type: PIXEL, ...settings({ 'Pixel.scrollAll': true }) },
  { id: 'blink', name: 'Blink', how: 'always', what: 'everything on it blinks, as an alarm does', type: PIXEL, ...settings({ 'Pixel.blinkAll': true }) },
  { id: 'smooth-bars', name: 'Smooth bars', how: 'its values change', what: 'every bar, slider and needle eases to its value', type: PIXEL, ...settings({ 'Pixel.smoothAll': true }) },
  { id: 'peak-hold', name: 'Peak hold', how: 'its values change', what: 'every bar holds its peak a moment', type: PIXEL, ...settings({ 'Pixel.peakAll': true }) },
  { id: 'slide-in', name: 'Slide in', how: 'a page shows', what: 'its elements slide in from the left, one after another', type: PIXEL, ...settings({ 'Pixel.elementEntry': 'slide' }) },
  { id: 'bounce-in', name: 'Bounce in', how: 'a page shows', what: 'its elements drop in from the top and bounce, one after another', type: PIXEL, ...settings({ 'Pixel.elementEntry': 'bounce' }) },
  { id: 'test-signal', name: 'Test signal', how: 'in Preview', what: 'what has nothing behind it moves, so the screen can be judged; never in a plug-in', type: PIXEL, ...settings({ 'Pixel.testSignal': 'program' }) },
];

const PHOSPHOR = [
  { id: 'afterglow', name: 'Afterglow', how: 'a dot goes out', what: 'a dot fades as it goes out, leaving trails behind what moves', type: PIXEL, ...settings({ 'Pixel.afterglowMs': 450 }) },
  { id: 'refresh-roll', name: 'Refresh roll', how: 'always', what: 'a brighter band rolls down the glass, as a filmed tube\'s does', type: PIXEL, ...settings({ 'Pixel.refreshRoll': true }) },
  { id: 'burn-in', name: 'Burn-in', how: 'a dot goes out', what: 'what was lit a long while stays faintly, and heals', type: PIXEL, ...settings({ 'Pixel.burnIn': true }) },
];

const BACKLIGHT = [
  { id: 'dim-when-idle', name: 'Dim when idle', how: 'nothing new for 10 s', what: 'the backlight dims to 30%; anything new wakes it', type: PIXEL, ...settings({ 'Pixel.idleDim': 10, 'Pixel.idleLevel': 30 }) },
  { id: 'flash-on-message', name: 'Flash on message', how: 'a message comes up', what: 'the backlight flashes twice as an overlay page comes up', type: PIXEL, ...settings({ 'Pixel.messageFlash': true }) },
];

export const PIXEL_PRESETS = buildComponentPresets({
  component: 'Pixel Display',
  prefix: 'pixel',
  groups: PIXEL_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, screens: SCREENS, power: POWER, change: CHANGE, pages: PAGES, elements: ELEMENTS, phosphor: PHOSPHOR, backlight: BACKLIGHT },
});

/** The phase each group was built in (docs/design/component-presets.md). */
export const PIXEL_PHASES = Object.freeze({
  attention: 1, screens: 1, power: 2, change: 2, pages: 1, elements: 2, phosphor: 2, backlight: 2,
});
