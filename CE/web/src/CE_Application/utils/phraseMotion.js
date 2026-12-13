/**
 * phraseMotion.js — the Phrase Sequencer's motion, as numbers: the Components showcase's twenty-eighth
 * part (docs/design/component-presets.md, The Phrase). Pure: the renderer (editor/PhraseRenderer.svelte)
 * asks it what a Demo's pattern and head are, which columns the head just left, and how a flash or a
 * thrown name looks some time after; nothing here is a note sent.
 *
 *   - Play: the playing column lit; each note flashing as it plays; the columns just played lit behind
 *     the head; each note's name thrown up as it plays.
 *   - Shape: the melody's contour through the notes in time; the gutter's label of each row that sounds
 *     lit; the bar lines flashing as the head crosses them; each note's velocity drawn in its cell.
 *   - The Demo: a pattern drawn painted cell by cell by a hand drawn as one and played (compose), or the
 *     pattern drawn moved up and down the scale (transpose), in Preview only, never a note sent, never in
 *     an exported plug-in; a hand that paints the grid takes it over.
 */

export const PHRASE_DEMOS = Object.freeze(['off', 'compose', 'transpose']);
export const PHRASE_DEMO_LABELS = Object.freeze({ off: 'Off', compose: 'Compose', transpose: 'Transpose' });

/** How long each thing lasts (ms). */
export const FLASH_MS = 320;
export const THROW_MS = 760;
export const BAR_MS = 360;
/** How many columns the head leaves lit behind it. */
export const TRAIL_STEPS = 3;
/** How long after a hand last let go before the Demo draws again. */
export const DEMO_RESUME_MS = 2000;
/** The Compose demo: a note painted every PAINT_MS, the melody then played a while, then cleared. */
export const PAINT_MS = 240;
export const LISTEN_MS = 4200;
/** The Transpose demo: the pattern moved a degree every SHIFT_MS, up and back down. */
export const SHIFT_MS = 1600;
export const SHIFTS = Object.freeze([0, 1, 2, 3, 2, 1, 0, -1, -2, -1]);

/** The melodies the Compose demo paints, one after the other: `[step, row]` in a 16 by 8 grid. */
export const DEMO_MELODIES = Object.freeze([
  Object.freeze([[0, 0], [2, 2], [3, 4], [4, 3], [6, 2], [8, 4], [9, 5], [10, 7], [12, 5], [13, 4], [14, 2]]),
  Object.freeze([[0, 4], [1, 4], [3, 2], [4, 1], [6, 0], [8, 2], [10, 4], [11, 6], [12, 7], [14, 5], [15, 4]]),
]);

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Phrase section, each a known word or false. */
export function phraseMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    columnGlow: on('columnGlow'),
    noteFlash: on('noteFlash'),
    headTrail: on('headTrail'),
    noteThrown: on('noteThrown'),
    contour: on('contour'),
    rowLight: on('rowLight'),
    barFlash: on('barFlash'),
    velocityBars: on('velocityBars'),
    demo: PHRASE_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const PHRASE_MOTION_SWITCHES = Object.freeze(['columnGlow', 'noteFlash', 'headTrail', 'noteThrown', 'contour', 'rowLight', 'barFlash', 'velocityBars']);
/** Whether any of it is on: a phrase with none of it draws as it always has. */
export function phraseMoves(motion) {
  return motion.demo !== 'off' || PHRASE_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A melody fitted to a grid of `steps` by `rows`: a note past either edge folded back onto it. */
function fitted(melody, steps, rows) {
  const s = Math.max(1, Math.round(num(steps, 16)));
  const r = Math.max(1, Math.round(num(rows, 8)));
  return melody.map(([step, row]) => [step % s, Math.min(r - 1, row)]);
}

/**
 * The Compose demo `t` ms in, over a grid of `steps` by `rows`: the pattern painted so far (a map keyed
 * "step:row", as a pattern is), the cell the hand is on (or null), and which melody. Each melody is
 * painted a note every PAINT_MS, played LISTEN_MS, then the next.
 */
export function composeAt(t, steps = 16, rows = 8) {
  const ms = Math.max(0, num(t, 0));
  const slots = DEMO_MELODIES.map((m) => m.length * PAINT_MS + LISTEN_MS);
  const lap = slots.reduce((a, b) => a + b, 0);
  let into = ms % lap;
  let k = 0;
  while (into >= slots[k]) { into -= slots[k]; k += 1; }
  const notes = fitted(DEMO_MELODIES[k], steps, rows);
  const painted = Math.min(notes.length, Math.floor(into / PAINT_MS) + 1);
  const pattern = {};
  for (const [step, row] of notes.slice(0, painted)) pattern[`${step}:${row}`] = { velocity: null, tie: false };
  const hand = painted < notes.length || into < notes.length * PAINT_MS ? { step: notes[painted - 1][0], row: notes[painted - 1][1] } : null;
  return { pattern, hand, melody: k };
}

/** The Transpose demo's shift (in rows) `t` ms in: up a degree at a time, back down, and below. */
export function shiftAt(t) {
  return SHIFTS[Math.floor(Math.max(0, num(t, 0)) / SHIFT_MS) % SHIFTS.length];
}
/** A pattern moved `shift` rows, its notes off the top or the bottom of `rows` left out. */
export function shiftedPattern(pattern = {}, shift = 0, rows = 8) {
  const out = {};
  for (const [key, cell] of Object.entries(pattern ?? {})) {
    const [step, row] = key.split(':').map(Number);
    const to = row + Math.round(num(shift, 0));
    if (to >= 0 && to < rows) out[`${step}:${to}`] = cell;
  }
  return out;
}
/** The Demo's own head `t` ms in, for a phrase that is not running: forward, `rate` steps a second. */
export function demoHeadAt(t, steps = 16, rate = 8) {
  return Math.floor((Math.max(0, num(t, 0)) / 1000) * Math.max(0.1, num(rate, 8))) % Math.max(1, Math.round(num(steps, 16)));
}

/** Whether the Demo draws: not while a hand paints the grid, nor for a while after it let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Play -----------------------------------------------------------------------------------------------

/** The columns the head just left, the nearest first, round the loop. */
export function trailOf(head, steps, count = TRAIL_STEPS) {
  const len = Math.max(1, Math.round(num(steps, 1)));
  const h = Math.round(num(head, 0));
  return Array.from({ length: Math.min(count, len - 1) }, (_, k) => (((h - k - 1) % len) + len) % len);
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** A name thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 16) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}

// --- Shape ----------------------------------------------------------------------------------------------

/** The melody's contour: for each step that has notes, its highest row, in step order. */
export function contourOf(pattern = {}, steps = 16) {
  const top = new Map();
  for (const key of Object.keys(pattern ?? {})) {
    const [step, row] = key.split(':').map(Number);
    if (!(step >= 0 && step < steps)) continue;
    if (!top.has(step) || top.get(step) < row) top.set(step, row);
  }
  return [...top.entries()].sort((a, b) => a[0] - b[0]).map(([step, row]) => ({ step, row }));
}
/** Whether the head is on a bar line (a step that begins a bar of `every` steps). */
export function onBar(step, every = 4) {
  return Math.round(num(step, -1)) >= 0 && Math.round(num(step, -1)) % Math.max(1, Math.round(num(every, 4))) === 0;
}
/** How tall a note's velocity bar is, as a share of its cell (velocity null: the phrase's default). */
export function velocityShare(cell, fallback = 100) {
  const v = cell?.velocity == null ? num(fallback, 100) : num(cell.velocity, 100);
  return Math.max(0.1, Math.min(1, v / 127));
}
