/**
 * labelMotion.js — the Label's motion, as numbers: the Components showcase's thirty-sixth part, the first
 * of the layout and text controls (docs/design/component-presets.md, The Label). Pure: the overlay
 * (editor/LabelMotion.svelte, drawn by CanvasControl over a Label's words) asks it how far an underline or
 * a marker is drawn some time after the words arrived or changed, whether the caret shows, where a marquee
 * has scrolled to, and what words a Demo says; nothing here is a value sent, and a Label sends none.
 *
 *   - Ink: an underline drawn on under the words, a marker swept on behind them, each as the panel opens
 *     and again each time the words change; a caret blinking after the last letter; words too long for
 *     the label scrolled across and back (marquee), resting at each end.
 *   - The Demo: the words changed in Preview, one after another from a list (words), or typed a letter
 *     at a time and taken back (type), so what plays as the words change plays; never in an exported
 *     plug-in. A pointer over the label holds it; two seconds after it leaves, it carries on.
 *
 * The text engine's own effects (utils/textEffects.js: Typewriter, Explode, Reel, Part, Wipe, Shimmer,
 * Roll, Push, Crossfade) are the Label's other presets: they play on it already.
 */

export const LABEL_DEMOS = Object.freeze(['off', 'words', 'type']);
export const LABEL_DEMO_LABELS = Object.freeze({ off: 'Off', words: 'Words', type: 'Type' });

/** How long each thing takes (ms). */
export const INK_MS = 520;
export const CARET_MS = 1060;
/** The marquee scrolls this many pixels a second, and rests this long at each end. */
export const MARQUEE_SPEED = 60;
export const MARQUEE_REST_MS = 1200;
/** How long after a pointer last left the label before the Demo carries on. */
export const DEMO_RESUME_MS = 2000;
/** The Words demo shows each word this long. */
export const WORDS_MS = 1700;
/** The Type demo types a letter in this long, holds the words, takes a letter back in this long, waits. */
export const TYPE_LETTER_MS = 95;
export const TYPE_HOLD_MS = 1500;
export const TYPE_BACK_MS = 45;
export const TYPE_GAP_MS = 420;
/** The words the Demo says after the label's own, where it has no list of its own. */
export const DEMO_WORDS = Object.freeze(['Cutoff', 'Resonance', 'Envelope', 'Drive']);

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const easeOut = (t) => 1 - (1 - t) ** 3;
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);

/** The motion settings of a Label section, each a known word or false. */
export function labelMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    inkUnderline: on('inkUnderline'),
    marker: on('marker'),
    caret: on('caret'),
    marquee: on('marquee'),
    demo: LABEL_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
    demoWords: typeof cfg?.demoWords === 'string' ? cfg.demoWords : '',
  };
}
export const LABEL_MOTION_SWITCHES = Object.freeze(['inkUnderline', 'marker', 'caret', 'marquee']);
/** Whether any of it is on: a label with none of it draws as it always has. */
export function labelMoves(motion) {
  return motion.demo !== 'off' || LABEL_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- Ink ------------------------------------------------------------------------------------------------

/** How much of an underline or a marker is drawn (0..1), `age` ms after the words arrived or changed. */
export function inkAt(age, ms = INK_MS) {
  const a = num(age, -1);
  if (a < 0) return 0;
  return a >= ms ? 1 : easeOut(a / ms);
}
/** Whether the caret shows `t` ms in: on for the first half of each blink. */
export function caretOn(t) {
  const ms = Math.max(0, num(t, 0));
  return (ms % CARET_MS) < CARET_MS / 2;
}

/**
 * Where a marquee has scrolled to `t` ms in (px, 0 or less), for words `over` px wider than the room
 * they have: rest at the start, scroll to the end, rest, scroll back. Nothing to scroll, nothing moves.
 */
export function marqueeAt(t, over) {
  const span = num(over, 0);
  if (span <= 0.5) return 0;
  const travel = (span / MARQUEE_SPEED) * 1000;
  const cycle = 2 * (MARQUEE_REST_MS + travel);
  const ms = Math.max(0, num(t, 0)) % cycle;
  if (ms < MARQUEE_REST_MS) return 0;
  if (ms < MARQUEE_REST_MS + travel) return -span * easeInOut((ms - MARQUEE_REST_MS) / travel);
  if (ms < 2 * MARQUEE_REST_MS + travel) return -span;
  return -span * (1 - easeInOut((ms - 2 * MARQUEE_REST_MS - travel) / travel));
}

// --- The Demo -------------------------------------------------------------------------------------------

/** The words the Demo goes through: the label's own first, then its list (comma-separated), or ours. */
export function demoWordList(own, list = '') {
  const mine = String(own ?? '').trim();
  const given = String(list ?? '').split(',').map((word) => word.trim()).filter(Boolean);
  const rest = (given.length ? given : DEMO_WORDS).filter((word) => word !== mine);
  return mine ? [mine, ...rest] : rest;
}

/** The Words demo `t` ms in: the word it shows, and which. */
export function wordsAt(t, words) {
  if (!words?.length) return { text: '', index: -1 };
  const index = Math.floor(Math.max(0, num(t, 0)) / WORDS_MS) % words.length;
  return { text: words[index], index };
}

/** How long the Type demo takes over one of `words` (its letters typed, held, taken back, a gap). */
export function typeSpan(word) {
  const n = Array.from(String(word ?? '')).length;
  return n * TYPE_LETTER_MS + TYPE_HOLD_MS + n * TYPE_BACK_MS + TYPE_GAP_MS;
}
/**
 * The Type demo `t` ms in, over `words` in turn: the letters typed so far, and whether it is typing (the
 * caret then steady, not blinking). Letters are graphemes enough for a label: an accent stays with its letter.
 */
export function typeAt(t, words) {
  if (!words?.length) return { text: '', typing: false, index: -1 };
  const total = words.reduce((sum, word) => sum + typeSpan(word), 0);
  let ms = Math.max(0, num(t, 0)) % total;
  let index = 0;
  while (ms >= typeSpan(words[index])) { ms -= typeSpan(words[index]); index += 1; }
  const letters = Array.from(words[index]);
  const n = letters.length;
  const typed = n * TYPE_LETTER_MS;
  let shown;
  let typing = true;
  if (ms < typed) shown = Math.floor(ms / TYPE_LETTER_MS) + 1;
  else if (ms < typed + TYPE_HOLD_MS) { shown = n; typing = false; }
  else if (ms < typed + TYPE_HOLD_MS + n * TYPE_BACK_MS) shown = n - Math.floor((ms - typed - TYPE_HOLD_MS) / TYPE_BACK_MS) - 1;
  else { shown = 0; typing = false; }
  return { text: letters.slice(0, Math.max(0, Math.min(n, shown))).join(''), typing, index };
}

/** Whether the Demo plays: not while a pointer is over the label, nor a while after it left. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
