/**
 * labelPresets.js — the Label's built-in presets: the Components showcase's thirty-sixth part, the first of
 * the layout and text controls (docs/design/component-presets.md, The Label), after the Touch strip, in
 * the library under Label.
 *
 * A Label is words on a panel, and the text engine (utils/textEffects.js) already plays on them. So:
 *
 *   Phase 1, what plays today: Attention, the whole label; Arrive, the words brought in as the panel
 *   opens (Typewriter, Explode, Reel, Part, Wipe, Shimmer); Change, the words swapped as they change
 *   (Roll, Push, Crossfade, Decode), the old ones leaving as the new arrive.
 *   Phase 2, drawn, its own (utils/labelMotion.js): Ink (an underline drawn on, a marker swept on, a
 *   caret, a marquee) and Demo (Words, Type: the words changed in Preview, so Change plays).
 *
 * Refused with the reason where they do not fit (animationPresetModel.js, labelRefuses): what is drawn
 * along the words on a label whose words follow a curve; a Demo on a label that shows a control's words.
 *
 * Ids `ce:label:<name>`, applied linked and carried by the panel as any other. Ink and Demo are settings
 * of the Label section. Nothing in any of them is sent: a Label sends nothing.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, words, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const LABEL_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole label' },
  { id: 'arrive', label: 'Arrive', note: 'the words brought in as the panel opens' },
  { id: 'change', label: 'Change', note: 'the words swapped as they change, the old leaving as the new arrive' },
  { id: 'ink', label: 'Ink', note: 'drawn on the words: a line, a marker, a caret, a marquee' },
  { id: 'demo', label: 'Demo', note: 'the words changed in Preview: never in a plug-in' },
]);

const LABEL = 'Label';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const CHANGED = { type: 'textChange', from: ['*'], to: ['*'] };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [key.includes('.') ? key : `Label.${key}`, value])));
/** A text effect on the label's own words. */
const onWords = (name, trigger, effect, way, effectSettings, extra = {}) => ({ ...words(name, trigger, '', effect, way, effectSettings, extra), targets: [{ path: 'Text' }] });
/** A swap: the new words in, the old ones out on a ghost of them, as the words change. */
const swap = (effect, inSettings, outSettings = inSettings) => ({
  wordsIn: onWords('wordsIn', CHANGED, effect, 'in', inSettings),
  wordsOut: onWords('wordsOut', CHANGED, effect, 'out', outSettings),
});

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: LABEL,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.06 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: LABEL,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.55 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "read this"', type: LABEL,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: LABEL,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.06, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: LABEL,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.06 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const ARRIVE = [
  {
    id: 'typewriter', name: 'Typewriter', how: 'panel opens', what: 'typed in a letter at a time', type: LABEL,
    animations: { typeIn: onWords('typeIn', ONCE_OPEN, 'typewriter', 'in', { split: 'letter', order: 'forward', stagger: 60, duration: 300 }, { delay: 250 }) },
  },
  {
    id: 'explode', name: 'Explode', how: 'panel opens', what: 'its letters fly in from all about and land', type: LABEL,
    animations: { explodeIn: onWords('explodeIn', ONCE_OPEN, 'explode', 'in', { split: 'letter', order: 'random', stagger: 22, duration: 640, scatter: 40, scale: 2.6 }, { delay: 250 }) },
  },
  {
    id: 'reel', name: 'Reel', how: 'panel opens', what: 'each letter rolls down through others onto itself', type: LABEL,
    animations: { reelIn: onWords('reelIn', ONCE_OPEN, 'reel', 'in', { split: 'letter', order: 'forward', stagger: 70, duration: 900, spins: 6 }, { delay: 250 }) },
  },
  {
    id: 'part', name: 'Part', how: 'panel opens', what: 'closes from both edges, as doors do', type: LABEL,
    animations: { partIn: onWords('partIn', ONCE_OPEN, 'part', 'in', { split: 'letter', order: 'forward', stagger: 0, duration: 900 }, { delay: 250 }) },
  },
  {
    id: 'wipe', name: 'Wipe', how: 'panel opens', what: 'wiped on from the left', type: LABEL,
    animations: { wipeIn: onWords('wipeIn', ONCE_OPEN, 'wipe', 'in', { split: 'whole', order: 'forward', stagger: 0, duration: 700, direction: 'right' }, { delay: 250 }) },
  },
  {
    id: 'shimmer', name: 'Shimmer', how: 'always', what: 'a light running along the letters, again and again', type: LABEL,
    animations: { shimmer: onWords('shimmer', ONCE_OPEN, 'shimmer', 'in', { split: 'letter', order: 'forward', stagger: 70, duration: 900, colour: 'FFFFFFFF' }, FOREVER) },
  },
];

const CHANGE = [
  {
    id: 'roll', name: 'Roll', how: 'words change', what: 'the old words roll up and away as the new roll up in', type: LABEL,
    animations: swap('roll', { split: 'whole', order: 'forward', stagger: 0, duration: 320, direction: 'up' }),
  },
  {
    id: 'push', name: 'Push', how: 'words change', what: 'the new words push the old ones out to the right', type: LABEL,
    animations: swap('push', { split: 'whole', order: 'forward', stagger: 0, duration: 340, direction: 'right' }),
  },
  {
    id: 'crossfade', name: 'Crossfade', how: 'words change', what: 'the old words fade as the new ones fade in', type: LABEL,
    animations: swap('crossfade', { split: 'whole', order: 'forward', stagger: 0, duration: 380 }),
  },
  {
    id: 'decode', name: 'Decode', how: 'words change', what: 'the new words decode through glyphs, as a code breaks', type: LABEL,
    animations: {
      wordsIn: onWords('wordsIn', CHANGED, 'reel', 'in', { split: 'letter', order: 'forward', stagger: 55, duration: 700, spins: 7, glyphs: 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#%&*+=?' }),
    },
  },
];

const INK = [
  { id: 'underline', name: 'Underline', how: 'words change', what: 'a line drawn on under the words as they change', type: LABEL, ...set({ inkUnderline: true }) },
  { id: 'marker', name: 'Marker', how: 'words change', what: 'a highlighter swept on behind the words', type: LABEL, ...set({ marker: true }) },
  { id: 'caret', name: 'Caret', how: 'always', what: 'a caret blinking after the last letter', type: LABEL, ...set({ caret: true }) },
  { id: 'marquee', name: 'Marquee', how: 'always', what: 'words too long for it scrolled across and back', type: LABEL, ...set({ marquee: true, 'Text.Multiline.wrapMode': 'none' }) },
];

const DEMO = [
  { id: 'words', name: 'Words', how: 'in Preview', what: 'its words changed, one after another', type: LABEL, ...set({ demo: 'words' }) },
  { id: 'type', name: 'Type', how: 'in Preview', what: 'its words typed a letter at a time, and taken back', type: LABEL, ...set({ demo: 'type', caret: true }) },
];

export const LABEL_PRESETS = buildComponentPresets({
  component: 'Label',
  prefix: 'label',
  groups: LABEL_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, arrive: ARRIVE, change: CHANGE, ink: INK, demo: DEMO },
});
