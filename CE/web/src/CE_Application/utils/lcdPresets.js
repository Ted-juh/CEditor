/**
 * lcdPresets.js — the LCD display's built-in presets: the Components showcase's sixth part
 * (docs/design/component-presets.md, The LCD display), after the Knob, the Slider, the Button, the
 * Choice group and the Meter, in the library under LCD.
 *
 * An LCD is where the eye goes to read a value or a name, so what plays on it is held to rules the
 * owner agreed: nothing leaves its cell, nothing takes a colour the screen does not have, each plays
 * once when something happens and settles. Every preset here is settings, as the Meter's Ballistics
 * are: what an LCD does is how its screen behaves, not an animation laid over it.
 *
 *   Phase 1, what it could already do: its own Motion (a line scrolling, a blink, a cursor) and a
 *   graphic panel's Screens (the preset turns the graphic panel on, as Lamp flash turns on a meter's
 *   lamp).
 *   Phase 2, its Screen effects (utils/lcdEffects.js), in the cells: Power as the panel opens, a
 *   Change of its words, a change of Pages, and the Backlight.
 *
 * Ids `ce:lcd:<name>`, applied linked and carried by the panel as any other.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { buildComponentPresets } from './componentPresetKit.js';

export const LCD_PRESET_GROUPS = Object.freeze([
  { id: 'motion', label: 'Motion', note: 'its own: a long line scrolling, a blink, a cursor' },
  { id: 'screens', label: 'Screens', note: 'a graphic panel\'s own layer; it turns the graphic panel on' },
  { id: 'power', label: 'Power', note: 'in the screen, as the panel opens' },
  { id: 'change', label: 'Change', note: 'in the cells that changed, as its words change' },
  { id: 'pages', label: 'Pages', note: 'as its page changes: a selector, an overlay, a soft key' },
  { id: 'backlight', label: 'Backlight', note: 'dimmed for want of anything new, flashed by a message' },
]);

const LCD = 'LcdDisplay';
const settings = (fields) => ({ fields, animations: {} });

const MOTION = [
  {
    id: 'marquee', name: 'Marquee', how: 'a line too long', what: 'a line longer than the screen scrolls across it, round and round', type: LCD,
    ...settings({ 'Display.scroll': 'left', 'Display.scrollMode': 'loop', 'Display.scrollSpeed': 4, 'Display.scrollRepeat': 0 }),
  },
  {
    id: 'ping-pong', name: 'Ping-pong', how: 'a line too long', what: 'a long line slides to its end and back', type: LCD,
    ...settings({ 'Display.scroll': 'left', 'Display.scrollMode': 'bounce', 'Display.scrollSpeed': 3, 'Display.scrollRepeat': 0 }),
  },
  {
    id: 'ticker-once', name: 'Ticker once', how: 'a line too long', what: 'a long line runs across twice, then rests on its start', type: LCD,
    ...settings({ 'Display.scroll': 'left', 'Display.scrollMode': 'loop', 'Display.scrollSpeed': 5, 'Display.scrollRepeat': 2 }),
  },
  {
    id: 'blink', name: 'Blink', how: 'always', what: 'its words blink, as an alarm does', type: LCD,
    ...settings({ 'Display.blink': true, 'Display.blinkRate': 500 }),
  },
  {
    id: 'cursor', name: 'Cursor', how: 'always', what: 'a block cursor blinks, waiting for an edit', type: LCD,
    ...settings({ 'Display.cursor': 'block', 'Display.cursorBlink': true }),
  },
];

const screen = (preset) => settings({ 'Display.panelType': 'graphic', 'Display.animMode': 'preset', 'Display.animPreset': preset, 'Display.animSpeed': 1 });
const SCREENS = [
  { id: 'wave', name: 'Wave', how: 'always', what: 'a wave rolls across the dots', type: LCD, ...screen('wave') },
  { id: 'scanner', name: 'Scanner', how: 'always', what: 'a bar sweeps back and forth', type: LCD, ...screen('scanner') },
  { id: 'rain', name: 'Rain', how: 'always', what: 'dots fall down the screen', type: LCD, ...screen('rain') },
  { id: 'starfield', name: 'Starfield', how: 'always', what: 'stars stream out from the middle', type: LCD, ...screen('starfield') },
  { id: 'spinner', name: 'Spinner', how: 'always', what: 'a spinner turns, as a screen does while it waits', type: LCD, ...screen('spinner') },
  { id: 'plasma', name: 'Plasma', how: 'always', what: 'a plasma pattern swirls', type: LCD, ...screen('plasma') },
];

const POWER = [
  { id: 'power-on', name: 'Power on', how: 'panel opens', what: 'the backlight fades up, then the rows come on, the top one first', type: LCD, ...settings({ 'Display.powerOn': 'fade' }) },
  { id: 'self-test', name: 'Self-test', how: 'panel opens', what: 'a row of solid blocks a moment, as a display shows before it is set up', type: LCD, ...settings({ 'Display.powerOn': 'selftest' }) },
  { id: 'warm-up', name: 'Warm up', how: 'panel opens', what: 'dim to full over a second, as a VFD warms', type: LCD, ...settings({ 'Display.powerOn': 'warmup' }) },
  { id: 'boot-splash', name: 'Boot splash', how: 'panel opens', what: 'a line of its own typed in and held, then the screen', type: LCD, ...settings({ 'Display.powerOn': 'splash' }) },
];

const CHANGE = [
  { id: 'roll-digits', name: 'Roll digits', how: 'its words change', what: 'only the characters that changed roll in their cells', type: LCD, ...settings({ 'Display.changeEffect': 'roll' }) },
  { id: 'flash-field', name: 'Flash field', how: 'its words change', what: 'what changed lights inverse a moment', type: LCD, ...settings({ 'Display.changeEffect': 'flash' }) },
  { id: 'type-over', name: 'Type over', how: 'its words change', what: 'what changed is typed again, left to right', type: LCD, ...settings({ 'Display.changeEffect': 'type' }) },
  { id: 'ghosting', name: 'Ghosting', how: 'its words change', what: 'the old characters fade away, as a slow LCD\'s do', type: LCD, ...settings({ 'Display.changeEffect': 'ghost' }) },
  { id: 'decode', name: 'Decode', how: 'its words change', what: 'what changed flickers through other glyphs and settles', type: LCD, ...settings({ 'Display.changeEffect': 'decode' }) },
];

const PAGES = [
  { id: 'wipe', name: 'Wipe', how: 'its page changes', what: 'the new page comes in a column at a time', type: LCD, ...settings({ 'Display.pageEffect': 'wipe' }) },
  { id: 'slide', name: 'Slide', how: 'its page changes', what: 'the new page slides in, pushing the old one off', type: LCD, ...settings({ 'Display.pageEffect': 'slide' }) },
  { id: 'blank', name: 'Blank', how: 'its page changes', what: 'a moment\'s blank between pages, as a clear', type: LCD, ...settings({ 'Display.pageEffect': 'blank' }) },
  { id: 'dissolve', name: 'Dissolve', how: 'its page changes', what: 'the cells change in a scattered order', type: LCD, ...settings({ 'Display.pageEffect': 'dissolve' }) },
];

const BACKLIGHT = [
  { id: 'dim-when-idle', name: 'Dim when idle', how: 'nothing new for 10 s', what: 'the backlight dims to 30%; anything new wakes it', type: LCD, ...settings({ 'Display.idleDim': 10, 'Display.idleLevel': 30 }) },
  { id: 'flash-on-message', name: 'Flash on message', how: 'a message comes up', what: 'the backlight flashes twice as an overlay page comes up', type: LCD, ...settings({ 'Display.messageFlash': true }) },
];

export const LCD_PRESETS = buildComponentPresets({
  component: 'LCD',
  prefix: 'lcd',
  groups: LCD_PRESET_GROUPS,
  byGroup: { motion: MOTION, screens: SCREENS, power: POWER, change: CHANGE, pages: PAGES, backlight: BACKLIGHT },
});

export const lcdPresetId = (slug) => `ce:lcd:${slug}`;
