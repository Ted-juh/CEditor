/**
 * keyboardPresets.js — the Keyboard's built-in presets: the Components showcase's seventh part
 * (docs/design/component-presets.md, The Keyboard), after the Knob, the Slider, the Button, the
 * Choice group, the Meter and the LCD, in the library under Keyboard.
 *
 *   Phase 1, what plays on a keyboard today: Attention, the whole keyboard; Playing, its own
 *   settings (latch, the scale lock).
 *   Phase 2, in the keys, like hardware: Travel (how a key goes down and comes up), Light (how a
 *   sounding key lights and fades), Notes in (Echo of MIDI in, a Demo), and, played per key, Words
 *   and Together.
 *
 * Ids `ce:keyboard:<name>`, applied linked and carried by the panel as any other. Travel, Light,
 * Playing and Notes in are settings, as the Meter's Ballistics are: how the keyboard behaves, not an
 * animation laid over it.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, emit, ONCE_OPEN, LIGHT, buildComponentPresets } from './componentPresetKit.js';

export const KEYBOARD_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole keyboard' },
  { id: 'playing', label: 'Playing', note: 'how it plays: a chord with one pointer, the panel\'s key' },
  { id: 'travel', label: 'Travel', note: 'how a key goes down and comes back up' },
  { id: 'light', label: 'Light', note: 'how a sounding key lights, and fades once let go' },
  { id: 'notes-in', label: 'Notes in', note: 'notes it shows that it did not play: drawn, never sent' },
  { id: 'words', label: 'Words', note: 'the names of what is played, thrown from the keys' },
  { id: 'together', label: 'Together', note: 'every key, one after another' },
]);

const KEYBOARD = 'Keyboard';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: KEYBOARD,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.025 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: KEYBOARD,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "play this"', type: KEYBOARD,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: KEYBOARD,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.04, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: KEYBOARD,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.03 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PLAYING = [
  { id: 'latch-chords', name: 'Latch chords', how: 'a key pressed', what: 'a key stays down until pressed again: a chord with one pointer', type: KEYBOARD, ...settings({ 'Keyboard.latch': true }) },
  { id: 'scale-guide', name: 'Scale guide', how: 'always', what: 'follows the panel\'s key; keys out of it are shaded', type: KEYBOARD, ...settings({ 'Keyboard.followPanelKey': true, 'Keyboard.scaleLock': 'off' }) },
  { id: 'snap-to-key', name: 'Snap to key', how: 'a key pressed', what: 'a key out of the panel\'s key plays the nearest one in it', type: KEYBOARD, ...settings({ 'Keyboard.followPanelKey': true, 'Keyboard.scaleLock': 'quantize' }) },
  { id: 'only-in-key', name: 'Only in key', how: 'a key pressed', what: 'a key out of the panel\'s key is drawn dead and sends nothing', type: KEYBOARD, ...settings({ 'Keyboard.followPanelKey': true, 'Keyboard.scaleLock': 'refuse' }) },
];

const dip = (pressMs, releaseMs, spring) => ({ 'Keyboard.keyTravel': 'dip', 'Keyboard.pressMs': pressMs, 'Keyboard.releaseMs': releaseMs, 'Keyboard.spring': spring });
const TRAVEL = [
  { id: 'dip', name: 'Dip', how: 'a key pressed', what: 'a key goes down: its front lip closes and a shadow falls from behind', type: KEYBOARD, ...settings(dip(40, 90, 0)) },
  { id: 'spring-back', name: 'Spring back', how: 'a key let go', what: 'comes back up past rest and settles, as a sprung key does', type: KEYBOARD, ...settings(dip(35, 340, 0.55)) },
  { id: 'heavy-action', name: 'Heavy action', how: 'a key pressed', what: 'goes down and comes up slowly, as a weighted key does', type: KEYBOARD, ...settings(dip(130, 260, 0)) },
  { id: 'feather', name: 'Feather', how: 'a key pressed', what: 'goes down and up almost at once, as a light synth action does', type: KEYBOARD, ...settings(dip(12, 40, 0)) },
];

const LIGHTS = [
  { id: 'held-glow', name: 'Held glow', how: 'a key held', what: 'a key that sounds glows in the held colour, past its edges', type: KEYBOARD, ...settings({ 'Keyboard.keyGlow': 0.8 }) },
  { id: 'velocity-colour', name: 'Velocity colour', how: 'a key played', what: 'a key lights paler the softer it was played', type: KEYBOARD, ...settings({ 'Keyboard.colourBy': 'velocity' }) },
  { id: 'afterglow', name: 'Afterglow', how: 'a key let go', what: 'a key\'s light fades slowly once it is let go', type: KEYBOARD, ...settings({ 'Keyboard.afterglowMs': 900 }) },
  { id: 'light-guide', name: 'Light guide', how: 'a key held', what: 'a lamp above each key lights while it sounds, as on a light-up keyboard', type: KEYBOARD, ...settings({ 'Keyboard.lightGuide': true, 'Keyboard.afterglowMs': 250 }) },
  { id: 'rainbow', name: 'Rainbow', how: 'a key held', what: 'each note lights in a colour of its own', type: KEYBOARD, ...settings({ 'Keyboard.colourBy': 'pitch' }) },
];

const NOTES_IN = [
  { id: 'echo-midi-in', name: 'Echo MIDI in', how: 'a note arrives', what: 'the keys show the notes arriving on MIDI in; nothing is sent', type: KEYBOARD, ...settings({ 'Keyboard.echo': true }) },
  { id: 'demo-phrase', name: 'Demo phrase', how: 'in Preview', what: 'plays a phrase in its own key, lighting keys and sending nothing', type: KEYBOARD, ...settings({ 'Keyboard.demo': 'phrase' }) },
  { id: 'demo-chords', name: 'Demo chords', how: 'in Preview', what: 'plays I, V, vi and IV in its own key, sending nothing', type: KEYBOARD, ...settings({ 'Keyboard.demo': 'chords' }) },
];

// A key going down, and a chord held: heard from what the keys show (keyframeAnimation.js
// NOTE_TRIGGER_TYPES), played, echoed or the demo's.
const NOTE_ON = { type: 'noteOn' };
const CHORD = { type: 'chord' };

const WORDS = [
  {
    id: 'note-names', name: 'Note names', how: 'a key goes down', what: 'the note\'s name rises from its key', type: KEYBOARD,
    animations: { noteNames: emit('noteNames', NOTE_ON, { shows: 'note', from: 'centre', direction: 'up', travel: 30, size: 12, duration: 900 }) },
  },
  {
    id: 'chord-names', name: 'Chord names', how: 'a chord is held', what: 'the chord\'s name rises over the keys', type: KEYBOARD,
    animations: { chordNames: emit('chordNames', CHORD, { shows: 'chord', from: 'tip', direction: 'up', travel: 26, size: 16, duration: 1400 }) },
  },
];

const TOGETHER = [
  {
    id: 'power-on-sweep', name: 'Power-on sweep', how: 'panel opens', what: 'every key lights in turn, low to high, as the panel opens', type: KEYBOARD,
    animations: { powerOnSweep: keyframes('powerOnSweep', ONCE_OPEN, 'pianoKey', [{ at: 0 }, { at: 0.35, fill: LIGHT }, { at: 1 }], 420, { delay: 250, easing: 'outQuad', optionStagger: 22, optionOrder: 'forward' }) },
  },
  {
    id: 'scale-reveal', name: 'Scale reveal', how: 'panel opens', what: 'the keys in the panel\'s key light up in turn', type: KEYBOARD,
    fields: { 'Keyboard.followPanelKey': true },
    animations: { scaleReveal: keyframes('scaleReveal', ONCE_OPEN, 'scaleKey', [{ at: 0 }, { at: 0.4, fill: LIGHT }, { at: 1 }], 520, { delay: 300, easing: 'outQuad', optionStagger: 45, optionOrder: 'forward' }) },
  },
  {
    id: 'glissando-trail', name: 'Glissando trail', how: 'a drag across the keys', what: 'the keys passed glow and fade behind the pointer', type: KEYBOARD,
    ...settings({ 'Keyboard.afterglowMs': 1400, 'Keyboard.keyGlow': 0.5 }),
  },
  {
    id: 'ripple', name: 'Ripple', how: 'a key goes down', what: 'a ripple runs out along the keys from the key pressed', type: KEYBOARD,
    animations: { ripple: keyframes('ripple', NOTE_ON, 'pianoKey', [{ at: 0, y: 0 }, { at: 0.35, y: 2.5, fill: LIGHT }, { at: 1, y: 0 }], 380, { easing: 'outQuad', optionStagger: 26, optionOrder: 'fromChosen' }) },
  },
];

export const KEYBOARD_PRESETS = buildComponentPresets({
  component: 'Keyboard',
  prefix: 'keyboard',
  groups: KEYBOARD_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, playing: PLAYING, travel: TRAVEL, light: LIGHTS, 'notes-in': NOTES_IN, words: WORDS, together: TOGETHER },
});

export const keyboardPresetId = (slug) => `ce:keyboard:${slug}`;
