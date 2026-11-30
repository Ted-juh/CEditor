/**
 * routerMotion.js — the Expression Router's motion, as numbers: the Components showcase's twenty-seventh
 * part (docs/design/component-presets.md, The Router). Pure: the renderer (editor/RouterRenderer.svelte)
 * asks it what a Demo's input is, what the input and the output left behind, which curve nodes the input
 * just crossed, and how a lane's peak falls; nothing here is a value sent.
 *
 *   - Input: its last two seconds drawn across the input bar, the source's lamp flaring as it moves, its
 *     value as the controller sends it (0 to 127).
 *   - Curve: the output's path along the curve, fading; the curve lit up to where the input is; a node
 *     flashing as the input passes it.
 *   - Lanes: wires from the curve's output to each lane, lit as the value flows; each lane's peak held a
 *     moment and falling; each lane glowing with its value.
 *   - The Demo: the input drawn moved by itself, a hand rolling a wheel up and down (sweep) or a breath
 *     swelling and letting go (breath), in Preview only, never a value sent, never in an exported plug-in;
 *     a hand on a curve node, or a real controller driving it, takes it over.
 */

export const ROUTER_DEMOS = Object.freeze(['off', 'sweep', 'breath']);
export const ROUTER_DEMO_LABELS = Object.freeze({ off: 'Off', sweep: 'Sweep', breath: 'Breath' });

/** How long each thing lasts (ms). */
export const HISTORY_MS = 2000;
export const TRACE_MS = 1200;
export const FLASH_MS = 480;
export const LAMP_MS = 420;
export const PEAK_HOLD_MS = 1200;
/** How fast a held peak falls once its hold is over (of the lane, per ms). */
export const PEAK_FALL = 0.0006;
/** How long after a hand last let go before the Demo moves the input again. */
export const DEMO_RESUME_MS = 2000;
/** The Sweep demo: the wheel from the bottom to the top and back in this long. */
export const SWEEP_MS = 4200;
/** The Breath demo: a breath drawn in, held, let go, then a rest, each its own depth. */
export const BREATH_IN_MS = 1100;
export const BREATH_HOLD_MS = 300;
export const BREATH_OUT_MS = 900;
export const BREATH_REST_MS = 800;
export const BREATH_MS = BREATH_IN_MS + BREATH_HOLD_MS + BREATH_OUT_MS + BREATH_REST_MS;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeOut = (t) => 1 - (1 - t) ** 3;
const easeIn = (t) => t * t * t;

/** The motion settings of a Router section, each a known word or false. */
export function routerMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    inputHistory: on('inputHistory'),
    sourceLamp: on('sourceLamp'),
    inputValue: on('inputValue'),
    curveTrace: on('curveTrace'),
    curveGlow: on('curveGlow'),
    nodeFlash: on('nodeFlash'),
    laneWires: on('laneWires'),
    peakHold: on('peakHold'),
    laneGlow: on('laneGlow'),
    demo: ROUTER_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const ROUTER_MOTION_SWITCHES = Object.freeze([
  'inputHistory', 'sourceLamp', 'inputValue', 'curveTrace', 'curveGlow', 'nodeFlash', 'laneWires', 'peakHold', 'laneGlow',
]);
/** Whether any of it is on: a router with none of it draws as it always has. */
export function routerMoves(motion) {
  return motion.demo !== 'off' || ROUTER_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A number in 0..1 from an integer, the same every time (a hash, not a random). */
function rng(n, salt = 0) {
  let h = (Math.imul(n | 0, 2654435761) ^ Math.imul(salt + 1, 40503)) >>> 0;
  h ^= h >>> 15; h = Math.imul(h, 2246822519) >>> 0; h ^= h >>> 13;
  return (h >>> 0) / 4294967296;
}

/** The Sweep demo's input `t` ms in: a wheel rolled up and down, from where the input sits (`from`). */
export function sweepAt(t, from = 0) {
  const start = Math.acos(Math.max(-1, Math.min(1, 1 - 2 * clamp01(num(from, 0)))));
  return clamp01(0.5 - 0.5 * Math.cos(start + (2 * Math.PI * Math.max(0, num(t, 0))) / SWEEP_MS));
}

/** The Breath demo's input `t` ms in: drawn in to a depth of its own, held, let go, a rest. */
export function breathAt(t) {
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / BREATH_MS);
  const into = ms - k * BREATH_MS;
  const depth = 0.55 + 0.45 * rng(k, 3);
  if (into < BREATH_IN_MS) return depth * easeOut(into / BREATH_IN_MS);
  if (into < BREATH_IN_MS + BREATH_HOLD_MS) return depth;
  const out = into - BREATH_IN_MS - BREATH_HOLD_MS;
  if (out < BREATH_OUT_MS) return depth * (1 - easeIn(out / BREATH_OUT_MS));
  return 0;
}

/** Whether the Demo moves the input: not while a hand drags a node or a controller drives it, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Input ----------------------------------------------------------------------------------------------

/** The input's history with `v` at `t` added, keeping HISTORY_MS of it. */
export function pushHistory(history = [], t, v) {
  const out = history.filter((h) => t - h.t <= HISTORY_MS);
  const last = out[out.length - 1];
  if (!last || t - last.t >= 30 || Math.abs(last.v - v) > 0.02) out.push({ t, v: clamp01(num(v, 0)) });
  return out;
}
/** The input as a MIDI controller sends it: 0 to 127. */
export function midiValue(v) {
  return Math.round(clamp01(num(v, 0)) * 127);
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}

// --- Curve ----------------------------------------------------------------------------------------------

/** The output's path with the point `(x, y)` at `t` added, keeping TRACE_MS of it. */
export function pushTrace(trace = [], t, x, y) {
  const out = trace.filter((h) => t - h.t <= TRACE_MS);
  const last = out[out.length - 1];
  if (!last || Math.hypot(x - last.x, y - last.y) > 0.004) out.push({ t, x, y });
  return out;
}
/** The nodes (indices) whose x the shaped input passed going from `a` to `b`. */
export function nodesCrossed(points = [], a, b) {
  const lo = Math.min(num(a, 0), num(b, 0));
  const hi = Math.max(num(a, 0), num(b, 0));
  if (hi - lo < 1e-6) return [];
  const out = [];
  points.forEach((p, i) => { const x = num(p?.x, -1); if (x > lo && x <= hi) out.push(i); });
  return out;
}

// --- Lanes ----------------------------------------------------------------------------------------------

/** A lane's peak given a new value at `t`: kept while higher than what it would show, else the new one. */
export function nextPeak(peak, v, t) {
  const shown = peakShown(peak, t);
  return !peak || v >= shown ? { v: clamp01(num(v, 0)), at: t } : peak;
}
/** Where a lane's peak shows at `t`: held PEAK_HOLD_MS, then falling. */
export function peakShown(peak, t) {
  if (!peak) return 0;
  const age = num(t, 0) - peak.at;
  return age <= PEAK_HOLD_MS ? peak.v : Math.max(0, peak.v - (age - PEAK_HOLD_MS) * PEAK_FALL);
}
/** Where the light along a wire is (0..1 along it) `t` ms in, each wire at its own offset. */
export function wireLightAt(t, i) {
  return (Math.max(0, num(t, 0)) / 700 + i * 0.29) % 1;
}
