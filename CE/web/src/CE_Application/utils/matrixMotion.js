/**
 * matrixMotion.js — the Mod Matrix's motion, as numbers: the Components showcase's eighteenth part
 * (docs/design/component-presets.md, The Matrix). Pure: the renderer (editor/MatrixRenderer.svelte) asks
 * it what a Demo's amounts are, where a route's pulse is, and how a cell looks some time after it changed;
 * nothing here is an amount sent.
 *
 *   - Routes: a pulse travelling each route, along its source's row to the cell and up to its
 *     destination, as fast as the route is deep; each cell glowing by its depth; each source's name
 *     pulsing at a rate of its own; under each destination, how much reaches it in all.
 *   - Under the hand: the amount thrown up as a cell is dragged; the cell, its source and its destination
 *     lit while held; a cell set from outside (a script, the synth) flashing as it changes.
 *   - The Demo: the amounts moving by themselves in Preview (each route breathing, or routes patched in
 *     and out one at a time), drawn and never sent, never in an exported plug-in; a hand takes it over.
 */
export const MATRIX_DEMOS = Object.freeze(['off', 'sweep', 'patch']);
export const MATRIX_DEMO_LABELS = Object.freeze({ off: 'Off', sweep: 'Sweep', patch: 'Patch' });

/** How long each thing lasts (ms). */
export const THROW_MS = 760;
export const FLASH_MS = 320;
/** A change bigger than this in one step is a jump (set from outside), not a drag or a sweep. */
export const JUMP = 0.15;
/** How long after a hand last let go before the Demo moves the amounts again. */
export const DEMO_RESUME_MS = 2000;
/**
 * The Patch demo's hand: it drags each route in for PATCH_DRAG_MS, lets go, the route holds for
 * PATCH_HOLD_MS, and is pulled out for PATCH_GAP_MS before the next.
 */
export const PATCH_DRAG_MS = 380;
export const PATCH_HOLD_MS = 1100;
export const PATCH_GAP_MS = 250;
export const PATCH_SLOT_MS = PATCH_DRAG_MS + PATCH_HOLD_MS + PATCH_GAP_MS;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Matrix section, each a known word or false. */
export function matrixMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    routePulse: on('routePulse'),
    cellGlow: on('cellGlow'),
    sourcePulse: on('sourcePulse'),
    destinationSum: on('destinationSum'),
    valueThrown: on('valueThrown'),
    activeHalo: on('activeHalo'),
    changeFlash: on('changeFlash'),
    demo: MATRIX_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const MATRIX_MOTION_SWITCHES = Object.freeze(['routePulse', 'cellGlow', 'sourcePulse', 'destinationSum', 'valueThrown', 'activeHalo', 'changeFlash']);
/** Whether any of it is on: a matrix with none of it draws as it always has. */
export function matrixMoves(motion) {
  return motion.demo !== 'off' || MATRIX_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo --------------------------------------------------------------------------------------

/**
 * The Demo's amounts `t` ms after it began, from the matrix's own (`base`, row-major, `rows` × `cols`):
 *   sweep: each route already patched breathes between a little and all of its depth, each at a rate of
 *          its own, never changing sign; the unpatched stay at nothing;
 *   patch: one route at a time is dragged in by a hand drawn as one (patchHandAt), let go, held and
 *          pulled out, walking the grid's diagonals, at ±0.75 by turns; everything else at nothing.
 * Within ±1 (0..1 where `bipolar` is off).
 */
export function demoAmountsAt(kind, t, base = [], rows = 1, cols = 1, { bipolar = true } = {}) {
  const r = Math.max(1, Math.round(num(rows, 1)));
  const c = Math.max(1, Math.round(num(cols, 1)));
  const n = r * c;
  const ms = Math.max(0, num(t, 0));
  if (kind === 'sweep') {
    return Array.from({ length: n }, (_, i) => {
      const a = clamp(num(base[i], 0), -1, 1);
      if (Math.abs(a) < 0.01) return 0;
      const rate = 0.0009 + 0.00045 * ((i * 7) % 5);
      const depth = 0.25 + 0.75 * (0.5 + 0.5 * Math.sin(ms * rate + i));
      return a * depth;
    });
  }
  if (kind === 'patch') {
    const hand = patchHandAt(ms, r, c, { bipolar });
    const out = new Array(n).fill(0);
    out[hand.idx] = hand.amount;
    return out;
  }
  return null;
}

/**
 * The Patch demo's hand `t` ms in: the cell it is on (`idx`), the amount it patches it to (`target`), the
 * amount the cell has now, whether the hand still holds it (dragging it in), and how long since it let go
 * (below 0 while it holds).
 */
export function patchHandAt(t, rows = 1, cols = 1, { bipolar = true } = {}) {
  const order = patchOrder(Math.max(1, Math.round(num(rows, 1))), Math.max(1, Math.round(num(cols, 1))));
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / PATCH_SLOT_MS) % order.length;
  const into = ms % PATCH_SLOT_MS;
  const target = bipolar ? (k % 2 ? -0.75 : 0.75) : 0.75;
  const holding = into < PATCH_DRAG_MS;
  let amount = 0;
  if (holding) amount = target * easeOut(into / PATCH_DRAG_MS);
  else if (into < PATCH_DRAG_MS + PATCH_HOLD_MS) amount = target;
  return { idx: order[k], target, amount, holding, sinceLetGo: into - PATCH_DRAG_MS };
}

/** The order the Patch demo walks the grid in: its diagonals, top-left to bottom-right. */
export function patchOrder(rows, cols) {
  const out = [];
  for (let d = 0; d < rows + cols - 1; d += 1) {
    for (let row = 0; row < rows; row += 1) {
      const col = d - row;
      if (col >= 0 && col < cols) out.push(row * cols + col);
    }
  }
  return out;
}

/** Whether the Demo moves the amounts: not while a hand holds a cell, nor for a while after it let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Routes ----------------------------------------------------------------------------------------

/** How long a route's pulse takes along its path: a full route 0.9 s, a shallow one nearly 3. */
export function pulsePeriod(amount) {
  return 900 + 2000 * (1 - clamp(Math.abs(num(amount, 0)), 0, 1));
}

/**
 * Each route's pulse `dt` ms on from `phases` (one per cell, 0..1, null where unpatched): how far along
 * its path, the path being its source's row from the row's start to the cell, then up the column to its
 * destination. As fast as the route is deep, and carried on from where it was as the depth changes (a
 * Sweep changes it every frame), so a pulse never jumps; a route newly patched starts at a place of its
 * own (`(i × 0.379) mod 1`), so the pulses do not march together.
 */
export function advancePulses(phases = [], dt = 0, amounts = []) {
  const step = Math.max(0, num(dt, 0));
  return amounts.map((amount, i) => {
    if (Math.abs(num(amount, 0)) < 0.02) return null;
    const from = Number.isFinite(phases[i]) ? phases[i] : (i * 0.379) % 1;
    return (from + step / pulsePeriod(amount)) % 1;
  });
}

/**
 * A point along a route's path at `p` (0..1): along the row from (x0, rowY) to the cell's middle, then up
 * the column to (colX, y0), the two legs as long as they are.
 */
export function routePoint(p, { x0, rowY, cellX, cellY, y0 }) {
  const across = Math.max(0, cellX - x0);
  const up = Math.max(0, cellY - y0);
  const total = Math.max(1, across + up);
  const d = clamp(num(p, 0), 0, 1) * total;
  if (d <= across) return { x: x0 + d, y: rowY };
  return { x: cellX, y: cellY - (d - across) };
}

/** How a cell glows by its depth (0..1). */
export function glowOf(amount) {
  return clamp(Math.abs(num(amount, 0)), 0, 1);
}

/** A source's name pulsing at a rate of its own (0..1): the first a slow LFO, each after it quicker. */
export function sourcePulseAt(t, row) {
  const rate = 0.0025 + 0.0012 * Math.round(num(row, 0));
  return 0.5 + 0.5 * Math.sin(Math.max(0, num(t, 0)) * rate);
}

/** How much reaches each destination in all: the sum of its column, within ±1 (0..1 unipolar). */
export function destinationSums(amounts = [], rows = 1, cols = 1, bipolar = true) {
  const out = [];
  for (let col = 0; col < cols; col += 1) {
    let s = 0;
    for (let row = 0; row < rows; row += 1) s += num(amounts[row * cols + col], 0);
    out.push(clamp(s, bipolar ? -1 : 0, 1));
  }
  return out;
}

// --- Under the hand ------------------------------------------------------------------------------------

/** The cells two lists of amounts differ in by more than JUMP: set from outside, not dragged or swept. */
export function jumpsBetween(before = [], after = []) {
  const out = [];
  for (let i = 0; i < Math.max(before.length, after.length); i += 1) {
    if (Math.abs(num(after[i], 0) - num(before[i], 0)) > JUMP) out.push(i);
  }
  return out;
}

/** The flash over a cell set from outside, `age` ms after (0..1). */
export function flashAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= FLASH_MS ? 0 : (1 - a / FLASH_MS) ** 2;
}

/** A value thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 22) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}

/** An amount as the words thrown say it: "+0.60", "−0.45", "0.00". */
export function amountText(amount) {
  const a = Math.round(clamp(num(amount, 0), -1, 1) * 100) / 100;
  if (a === 0) return '0.00';
  return `${a > 0 ? '+' : '−'}${Math.abs(a).toFixed(2)}`;
}
