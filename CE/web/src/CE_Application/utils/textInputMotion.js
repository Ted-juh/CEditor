/**
 * textInputMotion.js — the Text input's motion, as numbers: the Components showcase's thirty-ninth part
 * (docs/design/component-presets.md, The Text input). Pure: the overlay (editor/TextInputMotion.svelte,
 * drawn round the native field) asks it how a flash looks some time after a key or a commit, and what a
 * Demo types; nothing here is a value sent.
 *
 *   - Focus: a ring round the field while it has focus; a line drawn on under it; the field's name (its
 *     placeholder) floated up above it while there are words in it, where the placeholder would be hidden.
 *   - Type: the field's edge flashing at each key; the count of letters in it; the field flashing as a
 *     commit (Enter, or leaving it) lands.
 *   - The Demo: words typed into the field a letter at a time and taken back (type), or set in it one after
 *     another (words), in Preview only, drawn, never sent, never in an exported plug-in. A hand in the field
 *     takes it over; two seconds after it leaves, it carries on.
 *
 * The typing is the Label's (utils/labelMotion.js): the same letters at the same pace.
 */
import { typeAt as labelTypeAt, wordsAt as labelWordsAt } from './labelMotion.js';

export const TEXT_INPUT_DEMOS = Object.freeze(['off', 'type', 'words']);
export const TEXT_INPUT_DEMO_LABELS = Object.freeze({ off: 'Off', type: 'Type', words: 'Words' });

/** How long each thing takes (ms). */
export const KEY_FLASH_MS = 260;
export const COMMIT_FLASH_MS = 620;
/** How long after a hand last left the field before the Demo carries on. */
export const DEMO_RESUME_MS = 2000;
/** The words the Demo types where the field has no list of its own: things a patch might be called. */
export const DEMO_WORDS = Object.freeze(['Bright Pad', 'Bass 02', 'Glass Lead', 'Night Keys']);

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);

/** The motion settings of a TextInput section, each a known word or false. */
export function textInputMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    focusRing: on('focusRing'),
    focusLine: on('focusLine'),
    floatLabel: on('floatLabel'),
    keyFlash: on('keyFlash'),
    letterCount: on('letterCount'),
    commitFlash: on('commitFlash'),
    demo: TEXT_INPUT_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
    demoWords: typeof cfg?.demoWords === 'string' ? cfg.demoWords : '',
  };
}
export const TEXT_INPUT_MOTION_SWITCHES = Object.freeze(['focusRing', 'focusLine', 'floatLabel', 'keyFlash', 'letterCount', 'commitFlash']);
/** Whether any of it is on: a text input with none of it draws as it always has. */
export function textInputMoves(motion) {
  return motion.demo !== 'off' || TEXT_INPUT_MOTION_SWITCHES.some((key) => motion[key]);
}

/** A flash `age` ms after a key or a commit (0..1). */
export function flashAt(age, ms) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** The count's words for `text`: its letters, an accent with its letter. */
export function letterCount(text) {
  return Array.from(String(text ?? '')).length;
}

/** The words the Demo types: its list (comma-separated), or ours. */
export function demoWordList(list = '') {
  const given = String(list ?? '').split(',').map((word) => word.trim()).filter(Boolean);
  return given.length ? given : [...DEMO_WORDS];
}
/** The Demo `t` ms in: what the field shows, and whether a key was just struck (Type). */
export function demoAt(t, words, demo = 'type') {
  if (!words?.length) return { text: '', typing: false, index: -1 };
  if (demo === 'words') return { ...labelWordsAt(t, words), typing: false };
  return labelTypeAt(t, words);
}

/** Whether the Demo plays: not while a hand is in the field, nor a while after it left. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
