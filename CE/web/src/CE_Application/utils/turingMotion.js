/**
 * turingMotion.js — the Turing machine's motion, as numbers: the Components showcase's twenty-first part
 * (docs/design/component-presets.md, The Turing machine). Pure: the renderer
 * (editor/TuringRenderer.svelte) asks it what a Demo's register is, which steps the head just left, how
 * a step that changed looks some time after, and how locked the loop is; nothing here is a value sent.
 *
 *   - Step: the step playing glowing, flashing as the head reaches it, the steps just played lit behind
 *     it, the value of each thrown up as it plays.
 *   - Chance: a step that changes as it plays flashing, its old height left as a ghost, fading; how
 *     locked the loop is as a meter and a padlock; the loop's seam marked as the head comes round.
 *   - Gate: the gate's light flashing as a step opens it, the threshold drawn across the bars, a ring
 *     from the gate as it opens.
 *   - The Demo: the register drawn by a hand drawn as one, a new shape across it at a time (seed), or
 *     evolving by itself as chance sweeps from locked to wild and back (drift), in Preview only, never
 *     the register sent, never in an exported plug-in; a hand that paints the bars takes it over.
 */
import { shapeValue, DEMO_SHAPES } from './looperMotion.js';

export const TURING_DEMOS = Object.freeze(['off', 'seed', 'drift']);
export const TURING_DEMO_LABELS = Object.freeze({ off: 'Off', seed: 'Seed', drift: 'Drift' });

/** How long each thing lasts (ms). */
export const FLASH_MS = 360;
export const THROW_MS = 760;
export const GHOST_MS = 900;
export const RING_MS = 560;
export const SEAM_MS = 420;
/** How many steps the head leaves lit behind it. */
export const TRAIL_STEPS = 3;
/** How long after a hand last let go before the Demo draws again. */
export const DEMO_RESUME_MS = 2000;
/** The Seed demo's hand: it draws a shape across the register, then lets it play, before the next. */
export const SEED_DRAW_MS = 1400;
export const SEED_HOLD_MS = 1800;
export const SEED_SLOT_MS = SEED_DRAW_MS + SEED_HOLD_MS;
/** The Drift demo's chance goes from locked to wild and back in this long. */
export const DRIFT_LAP_MS = 12000;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Turing section, each a known word or false. */
export function turingMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    headGlow: on('headGlow'),
    stepFlash: on('stepFlash'),
    headTrail: on('headTrail'),
    valueThrown: on('valueThrown'),
    changeFlash: on('changeFlash'),
    changeGhost: on('changeGhost'),
    lockMeter: on('lockMeter'),
    loopSeam: on('loopSeam'),
    gateFlash: on('gateFlash'),
    thresholdLine: on('thresholdLine'),
    gateRing: on('gateRing'),
    demo: TURING_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const TURING_MOTION_SWITCHES = Object.freeze([
  'headGlow', 'stepFlash', 'headTrail', 'valueThrown', 'changeFlash', 'changeGhost', 'lockMeter', 'loopSeam', 'gateFlash', 'thresholdLine', 'gateRing',
]);
/** Whether any of it is on: a Turing machine with none of it draws as it always has. */
export function turingMoves(motion) {
  return motion.demo !== 'off' || TURING_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A shape across a register of `length` steps. */
function shapeSteps(kind, length) {
  return Array.from({ length }, (_, i) => clamp01(shapeValue(kind, (i + 0.5) / length)));
}

/**
 * The Seed demo `t` ms in, over a register of `length` steps whose own values are `base`: the register
 * as drawn so far, the pen ({ x: 0..1 across the register, v }) while the hand draws, or null.
 */
export function seedDemoAt(t, base = [], length = 8) {
  const len = Math.max(1, Math.round(num(length, 8)));
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / SEED_SLOT_MS);
  const into = ms - k * SEED_SLOT_MS;
  const kind = DEMO_SHAPES[k % DEMO_SHAPES.length];
  const before = k === 0
    ? Array.from({ length: len }, (_, i) => clamp01(num(base[i], 0)))
    : shapeSteps(DEMO_SHAPES[(k - 1) % DEMO_SHAPES.length], len);
  const next = shapeSteps(kind, len);
  if (into >= SEED_DRAW_MS) return { steps: next, pen: null };
  const x = into / SEED_DRAW_MS;
  const reached = Math.floor(x * len);
  const steps = before.map((v, i) => (i < reached ? next[i] : v));
  return { steps, pen: { x, v: clamp01(shapeValue(kind, x)) } };
}

/** A number in 0..1 from an integer, the same every time (a hash, not a random). */
function rng(n, salt = 0) {
  let h = (Math.imul(n | 0, 2654435761) ^ Math.imul(salt + 1, 40503)) >>> 0;
  h ^= h >>> 15; h = Math.imul(h, 2246822519) >>> 0; h ^= h >>> 13;
  return (h >>> 0) / 4294967296;
}

/** How wild the Drift demo is `t` ms in: from locked to wild and back (0..1). */
export function driftChanceAt(t) {
  return 0.5 - 0.5 * Math.cos((Math.max(0, num(t, 0)) / DRIFT_LAP_MS) * Math.PI * 2);
}

/**
 * The Drift demo `t` ms in, over a register of `length` steps whose own values are `base`, stepping
 * `rate` steps a second: the register as it has evolved, each step's value changed by chance as the
 * Demo's own head passes it, the chance now, and the Demo's step count. The same `t` gives the same
 * register: each step's value is that of its last change, looked for back from now.
 */
export function driftDemoAt(t, base = [], length = 8, rate = 2) {
  const len = Math.max(1, Math.round(num(length, 8)));
  const ms = Math.max(0, num(t, 0));
  const perStep = 1000 / Math.max(0.1, num(rate, 2));
  const k = Math.floor(ms / perStep);
  const steps = Array.from({ length: len }, (_, i) => clamp01(num(base[i], 0)));
  const found = new Array(len).fill(false);
  let left = len;
  for (let j = k; j >= 0 && left > 0 && k - j < 600; j -= 1) {
    const i = j % len;
    if (found[i]) continue;
    if (rng(j, 1) < driftChanceAt(j * perStep)) { steps[i] = rng(j, 2); found[i] = true; left -= 1; }
  }
  return { steps, chance: driftChanceAt(ms), step: k };
}

/** Whether the Demo draws: not while a hand paints the bars, nor for a while after it let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Steps ------------------------------------------------------------------------------------------------

/** The steps the head just left, the nearest first, round the loop. */
export function trailOf(head, length, count = TRAIL_STEPS) {
  const len = Math.max(1, Math.round(num(length, 1)));
  const h = Math.round(num(head, 0));
  return Array.from({ length: Math.min(count, len - 1) }, (_, k) => (((h - k - 1) % len) + len) % len);
}
/** Whether the head came round the loop's seam between two steps. */
export function wrapped(prev, head) {
  return num(head, 0) < num(prev, 0);
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** A value thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 16) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}
/** A ring from the gate `age` ms after it opened: `{ r, a }`, or null once gone. */
export function ringAt(age, reach = 12) {
  const a = num(age, -1);
  if (a < 0 || a >= RING_MS) return null;
  const p = a / RING_MS;
  return { r: 3 + reach * easeOut(p), a: (1 - p) ** 1.5 };
}
/** How much of a changed step's old height is left, `age` ms after it changed (0..1). */
export function ghostAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= GHOST_MS ? 0 : (1 - a / GHOST_MS) ** 1.2;
}
/** The steps that changed between two registers (not by a hand), beyond a hair. */
export function changedSteps(before = [], after = []) {
  const out = [];
  for (let i = 0; i < after.length; i += 1) if (before[i] !== undefined && Math.abs(num(after[i], 0) - num(before[i], 0)) > 1e-4) out.push(i);
  return out;
}
/** A step's value as it is thrown: a whole number to 100. */
export function valueText(v) {
  return String(Math.round(clamp01(num(v, 0)) * 100));
}
/** How locked the loop is (1 locked, 0 a new value every step), and whether the padlock is shut. */
export function lockOf(randomness) {
  const r = clamp01(num(randomness, 0));
  return { locked: 1 - r, shut: r <= 0.001 };
}
