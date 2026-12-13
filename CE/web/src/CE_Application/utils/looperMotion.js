/**
 * looperMotion.js — the Gesture Looper's motion, as numbers: the Components showcase's nineteenth part
 * (docs/design/component-presets.md, The Looper). Pure: the renderer (editor/LooperRenderer.svelte) asks
 * it what a Demo's takes are, where the trail lies, when a lap began and how a spark, a flash or a take
 * swapped looks some time after; nothing here is a value sent.
 *
 *   - Loop: the lanes flashing as the loop comes round; a wash behind the playhead; the part of each
 *     curve played this lap lit; four lamps counting the laps.
 *   - Curve: the playhead's bead glowing by its value; each lane's value at the playhead as a number;
 *     a spark where a curve turns, as the playhead passes it; a level at each lane's end, what it sends.
 *   - Record: the lane being recorded rimmed in red; the pen's tip and its last stroke glowing; the old
 *     take fading out as the new one settles in.
 *   - The Demo: takes drawn by a hand drawn as one, a lane at a time (draw), or each lane's curve turning
 *     from one shape into the next (shapes), in Preview only, never stored, never sent, never in an
 *     exported plug-in; a hand that records takes it over.
 */
import { laneValueAt } from './looperLayout.js';

export const LOOPER_DEMOS = Object.freeze(['off', 'draw', 'shapes']);
export const LOOPER_DEMO_LABELS = Object.freeze({ off: 'Off', draw: 'Draw', shapes: 'Shapes' });

/** How long each thing lasts (ms). */
export const FLASH_MS = 380;
export const SPARK_MS = 520;
export const SWAP_MS = 700;
/** How much of the loop the trail behind the playhead covers. */
export const TRAIL_SPAN = 0.12;
/** The lamps the laps are counted on. */
export const LAP_LAMPS = 4;
/** How long after a hand last let go before the Demo draws again. */
export const DEMO_RESUME_MS = 2000;
/** The Draw demo's hand: it draws a take for DRAW_MS, then lets it play for HOLD_MS before the next. */
export const DRAW_MS = 1600;
export const HOLD_MS = 1400;
export const DRAW_SLOT_MS = DRAW_MS + HOLD_MS;
/** The Shapes demo holds each shape this long, the last SHAPE_MORPH_MS of it turning into the next. */
export const SHAPE_MS = 3200;
export const SHAPE_MORPH_MS = 1000;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const wrap01 = (v) => ((num(v, 0) % 1) + 1) % 1;
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);

/** The motion settings of a Looper section, each a known word or false. */
export function looperMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    lapFlash: on('lapFlash'),
    playheadTrail: on('playheadTrail'),
    playedLit: on('playedLit'),
    lapLamps: on('lapLamps'),
    beadGlow: on('beadGlow'),
    readout: on('readout'),
    peakSpark: on('peakSpark'),
    level: on('level'),
    recGlow: on('recGlow'),
    penTrail: on('penTrail'),
    takeSwap: on('takeSwap'),
    demo: LOOPER_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const LOOPER_MOTION_SWITCHES = Object.freeze([
  'lapFlash', 'playheadTrail', 'playedLit', 'lapLamps', 'beadGlow', 'readout', 'peakSpark', 'level', 'recGlow', 'penTrail', 'takeSwap',
]);
/** Whether any of it is on: a looper with none of it draws as it always has. */
export function looperMoves(motion) {
  return motion.demo !== 'off' || LOOPER_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- Shapes a Demo draws -------------------------------------------------------------------------------

export const DEMO_SHAPES = Object.freeze(['sine', 'ramp', 'steps', 'hump', 'saw', 'wander']);
const SHAPE_POINTS = 24;

/** The value of a Demo's shape at `t` (0..1 across the loop), 0..1. */
export function shapeValue(kind, t) {
  const x = wrap01(t);
  switch (kind) {
    case 'sine': return 0.5 + 0.38 * Math.sin(x * Math.PI * 2);
    case 'ramp': return 0.12 + 0.76 * x;
    case 'steps': return [0.2, 0.75, 0.45, 0.9][Math.min(3, Math.floor(x * 4))];
    case 'hump': return 0.15 + 0.7 * Math.sin(x * Math.PI) ** 2;
    case 'saw': return 0.85 - 0.7 * ((x * 2) % 1);
    case 'wander': return clamp(0.5 + 0.22 * Math.sin(x * 9.4 + 1) + 0.16 * Math.sin(x * 23 + 2) + 0.08 * Math.sin(x * 41), 0, 1);
    default: return 0.5;
  }
}
/** A Demo's shape as a take: points across the loop, as a hand would leave them. */
export function shapePoints(kind, count = SHAPE_POINTS) {
  return Array.from({ length: count + 1 }, (_, i) => {
    const t = Math.min(0.999, i / count);
    return { t, v: shapeValue(kind, t) };
  });
}
const shapeOfSlot = (slot) => DEMO_SHAPES[((slot % DEMO_SHAPES.length) + DEMO_SHAPES.length) % DEMO_SHAPES.length];

// --- The Demo -------------------------------------------------------------------------------------------

/**
 * The Draw demo `t` ms in, over `laneCount` lanes whose own takes are `base` (points per lane): the lane
 * its hand is on and whether it is drawing, where its pen is ({ t, v }) and the take so far (`partial`,
 * in the order drawn); each lane's take as drawn last (`takes`), the one before it (`before`) and when
 * it was let go (`doneAt`, ms into the Demo, or -1 for a lane it has not drawn yet).
 */
export function drawDemoAt(t, laneCount = 1, base = []) {
  const lanes = Math.max(1, Math.round(num(laneCount, 1)));
  const ms = Math.max(0, num(t, 0));
  const slot = Math.floor(ms / DRAW_SLOT_MS);
  const into = ms - slot * DRAW_SLOT_MS;
  const lane = slot % lanes;
  const drawing = into < DRAW_MS;
  const takes = [];
  const before = [];
  const doneAt = [];
  for (let i = 0; i < lanes; i += 1) {
    // The last slot of this lane's that is finished: this one once drawn, else the one a round before.
    let last = slot - ((slot - i) % lanes + lanes) % lanes;
    if (last === slot && drawing) last -= lanes;
    takes.push(last >= 0 ? shapePoints(shapeOfSlot(last)) : (base[i] ?? []));
    before.push(last - lanes >= 0 ? shapePoints(shapeOfSlot(last - lanes)) : (base[i] ?? []));
    doneAt.push(last >= 0 ? last * DRAW_SLOT_MS + DRAW_MS : -1);
  }
  let pen = null;
  let partial = [];
  if (drawing) {
    const at = into / DRAW_MS;
    const kind = shapeOfSlot(slot);
    const steps = Math.max(1, Math.floor(at * SHAPE_POINTS * 2));
    partial = Array.from({ length: steps + 1 }, (_, k) => {
      const x = Math.min(at, k / (SHAPE_POINTS * 2));
      return { t: x, v: shapeValue(kind, x) };
    });
    pen = { t: at, v: shapeValue(kind, at) };
  }
  return { lane, drawing, pen, partial, takes, before, doneAt };
}

/** The Shapes demo `t` ms in: each lane's curve, turning from one shape into the next, lanes out of step. */
export function shapesDemoAt(t, laneCount = 1) {
  const lanes = Math.max(1, Math.round(num(laneCount, 1)));
  const ms = Math.max(0, num(t, 0));
  return Array.from({ length: lanes }, (_, i) => {
    const local = ms + i * (SHAPE_MS / 2);
    const k = Math.floor(local / SHAPE_MS);
    const into = local - k * SHAPE_MS;
    const a = shapeOfSlot(k * 2 + i);
    const b = shapeOfSlot(k * 2 + 2 + i);
    const f = into < SHAPE_MS - SHAPE_MORPH_MS ? 0 : easeInOut((into - (SHAPE_MS - SHAPE_MORPH_MS)) / SHAPE_MORPH_MS);
    return Array.from({ length: SHAPE_POINTS + 1 }, (_, j) => {
      const x = Math.min(0.999, j / SHAPE_POINTS);
      return { t: x, v: shapeValue(a, x) * (1 - f) + shapeValue(b, x) * f };
    });
  });
}

/** Whether the Demo draws: not while a hand records, nor for a while after it let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- The loop -------------------------------------------------------------------------------------------

/** Whether the playhead came round the loop's seam between two phases. */
export function lapped(prev, phase) {
  return num(phase, 0) < num(prev, 0) - 0.5;
}
/** The lap flash, `age` ms after the loop came round (0..1). */
export function flashAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= FLASH_MS ? 0 : (1 - a / FLASH_MS) ** 2;
}
/** Which of the lap lamps is lit after `laps` laps. */
export function lampOf(laps) {
  return ((Math.round(num(laps, 0)) % LAP_LAMPS) + LAP_LAMPS) % LAP_LAMPS;
}

/**
 * The wash behind the playhead as `count` slices, each `{ t0, t1, a }` across the loop (0..1), the
 * nearest the playhead the brightest; a slice past the seam goes round to the loop's end.
 */
export function trailSlices(phase, span = TRAIL_SPAN, count = 8) {
  const p = wrap01(phase);
  const out = [];
  for (let k = 0; k < count; k += 1) {
    const hi = p - (k * span) / count;
    const lo = p - ((k + 1) * span) / count;
    const a = 0.32 * (1 - k / count);
    if (lo >= 0) out.push({ t0: lo, t1: hi, a });
    else if (hi <= 0) out.push({ t0: lo + 1, t1: hi + 1, a });
    else { out.push({ t0: 0, t1: hi, a }); out.push({ t0: lo + 1, t1: 1, a }); }
  }
  return out;
}

// --- The curve ------------------------------------------------------------------------------------------

/** Where a take turns (its peaks and troughs), sampled across the loop: `{ t, v }` each. */
export function turningPoints(points = [], rest = 0, samples = 96) {
  if (!Array.isArray(points) || points.length < 2) return [];
  const vs = Array.from({ length: samples }, (_, i) => laneValueAt(points, i / samples, rest));
  const out = [];
  for (let i = 0; i < samples; i += 1) {
    const a = vs[(i - 1 + samples) % samples];
    const b = vs[i];
    const c = vs[(i + 1) % samples];
    const peak = b > a + 1e-4 && b >= c + 1e-4;
    const trough = b < a - 1e-4 && b <= c - 1e-4;
    if (peak || trough) out.push({ t: i / samples, v: b });
  }
  return out;
}
/** Whether the playhead passed `t` going from `prev` to `phase`, round the seam too. */
export function passed(prev, phase, t) {
  const a = wrap01(prev);
  const b = wrap01(phase);
  const x = wrap01(t);
  if (a === b) return false;
  return a < b ? x > a && x <= b : x > a || x <= b;
}
/** A spark where a curve turned, `age` ms after the playhead passed it: `{ r, a }`, or null once gone. */
export function sparkAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= SPARK_MS) return null;
  const p = a / SPARK_MS;
  return { r: 3 + 11 * (1 - (1 - p) ** 2), a: (1 - p) ** 1.5 };
}
/** A value as the readout says it: two places. */
export function readoutText(v) {
  return clamp(num(v, 0), 0, 1).toFixed(2);
}

// --- Record ---------------------------------------------------------------------------------------------

/** The rim round a lane being recorded, swelling and settling (0..1). */
export function recPulseAt(t) {
  return 0.5 + 0.5 * Math.sin(Math.max(0, num(t, 0)) * 0.009);
}
/** The pen's last stroke: the last `count` points of a take in the order drawn, the newest last. */
export function penStroke(points = [], count = 10) {
  return Array.isArray(points) ? points.slice(-Math.max(2, count)) : [];
}
/** A take swapped `age` ms ago: how much of the old one is left, and how bright the new one is (0..1). */
export function swapAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= SWAP_MS) return null;
  const p = a / SWAP_MS;
  return { ghost: (1 - p) ** 1.5, flash: p < 0.35 ? 1 : (1 - (p - 0.35) / 0.65) ** 2 };
}
/** Whether two takes differ (a new one recorded, or a Demo's), by their points. */
export function takesDiffer(a = [], b = []) {
  if (a === b) return false;
  if ((a?.length ?? 0) !== (b?.length ?? 0)) return true;
  for (let i = 0; i < a.length; i += 1) if (Math.abs(a[i].t - b[i].t) > 1e-6 || Math.abs(a[i].v - b[i].v) > 1e-6) return true;
  return false;
}
