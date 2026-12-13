/**
 * comboboxMotion.js — the Combobox's motion, as numbers: the Components showcase's thirty-seventh part
 * (docs/design/component-presets.md, The Combobox). Pure: the overlay (editor/ComboboxMotion.svelte, over
 * the box) and the Preview surface's list (editor/PanelPreviewSurface.svelte) ask it how a flash looks some
 * time after a choice, where the dots and the count put the choice among the options, how the list drops
 * open, and what a Demo chooses; nothing here is a value sent.
 *
 *   - Open: the arrow turned over while the list is open; the list dropping open from the box, its rows
 *     arriving one after another; the highlight gliding from row to row; the box flashing as a choice lands.
 *   - Place: a dot for each option along the foot, the chosen one lit; the choice's place counted, 3/8.
 *   - The Demo: an option chosen now and then in Preview, the next in turn (step) or any other (jump),
 *     drawn only, never sent, never in an exported plug-in. Opening the list or choosing takes it over;
 *     two seconds after, it carries on.
 *
 * What the words do as the choice changes is the text engine's (utils/textEffects.js): the Combobox's
 * Choose presets are its swaps, and play on it already.
 */

export const COMBOBOX_DEMOS = Object.freeze(['off', 'step', 'jump']);
export const COMBOBOX_DEMO_LABELS = Object.freeze({ off: 'Off', step: 'Step', jump: 'Jump' });

/** How long each thing takes (ms). */
export const FLASH_MS = 520;
export const ARROW_MS = 220;
export const DROP_MS = 220;
export const ROW_STAGGER_MS = 28;
export const GLIDE_MS = 140;
/** How long after a hand last chose, or the list last closed, before the Demo carries on. */
export const DEMO_RESUME_MS = 2000;
/** The Demo chooses once in this long. */
export const DEMO_STEP_MS = 1500;
/** At most this many dots; more options than that are counted, not dotted. */
export const MAX_DOTS = 12;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);

/** The motion settings of a Combobox section, each a known word or false. */
export function comboboxMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    arrowTurn: on('arrowTurn'),
    listDrop: on('listDrop'),
    highlightGlide: on('highlightGlide'),
    pickFlash: on('pickFlash'),
    optionDots: on('optionDots'),
    optionCount: on('optionCount'),
    demo: COMBOBOX_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const COMBOBOX_MOTION_SWITCHES = Object.freeze(['arrowTurn', 'listDrop', 'highlightGlide', 'pickFlash', 'optionDots', 'optionCount']);
/** Whether any of it is on: a combobox with none of it draws as it always has. */
export function comboboxMoves(motion) {
  return motion.demo !== 'off' || COMBOBOX_MOTION_SWITCHES.some((key) => motion[key]);
}
/** What the Preview surface's list plays: dropping open, and the highlight gliding. */
export function comboboxListMoves(motion) {
  return motion.listDrop || motion.highlightGlide;
}

// --- Open -----------------------------------------------------------------------------------------------

/** A flash `age` ms after a choice landed (0..1). */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** How long the list's row `index` waits before it arrives, as the list drops open. */
export function rowDelay(index) {
  return Math.max(0, Math.floor(num(index, 0))) * ROW_STAGGER_MS;
}

// --- Place ----------------------------------------------------------------------------------------------

/** The chosen option's place among `count`: its index, or -1 when none is chosen. */
export function placeOf(rows, shown) {
  const words = String(shown ?? '');
  return (rows ?? []).findIndex((row) => String(row?.displayText ?? row?.label ?? row?.internalValue ?? '') === words);
}
/** The dots along the foot: one an option, the chosen one lit; none past MAX_DOTS. */
export function dotsFor(count, chosen) {
  const n = Math.max(0, Math.floor(num(count, 0)));
  if (n < 2 || n > MAX_DOTS) return [];
  return Array.from({ length: n }, (_, i) => ({ i, lit: i === chosen }));
}
/** The count's words: "3/8", or "–/8" with none chosen. */
export function countText(count, chosen) {
  const n = Math.max(0, Math.floor(num(count, 0)));
  return `${chosen >= 0 && chosen < n ? chosen + 1 : '–'}/${n}`;
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A pseudo-random option other than `from`, the same every time for the same step. */
function jumpFrom(from, k, count) {
  const h = Math.abs(Math.sin((k + 1) * 12.9898) * 43758.5453) % 1;
  const other = Math.floor(h * (count - 1));
  return other >= from ? other + 1 : other;
}
/** The option the Demo shows `t` ms in, of `count`, from `start`: the next in turn (step), or any other. */
export function demoChoice(t, count, start = 0, demo = 'step') {
  const n = Math.max(0, Math.floor(num(count, 0)));
  if (n < 2) return n === 1 ? 0 : -1;
  const k = Math.floor(Math.max(0, num(t, 0)) / DEMO_STEP_MS);
  const from = Math.min(n - 1, Math.max(0, Math.floor(num(start, 0))));
  if (demo !== 'jump') return (from + k) % n;
  let at = from;
  for (let j = 0; j < k; j += 1) at = jumpFrom(at, j, n);
  return at;
}

/** Whether the Demo chooses: not while the list is open, nor a while after a hand chose or it closed. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
