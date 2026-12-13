/**
 * macroMotion.js — the Macro's motion, as numbers: the Components showcase's twentieth part
 * (docs/design/component-presets.md, The Macro). Pure: the renderer (editor/MacroRenderer.svelte) asks it
 * where a Demo's knob is, what was drawn a moment ago, how far round the ring's ticks are lit and how a
 * flash or a value thrown looks some time after; nothing here is a value sent.
 *
 *   - Knob: a glow along the ring, as bright as the turn is far; ticks round the ring lit as the turn
 *     passes them; a trail behind the pointer as it turns; the value thrown up as a hand lets go.
 *   - Lanes: light running along each lane's bar as it moves; the lanes following a moment after one
 *     another; each lane's whole reach drawn faint; the curve each follows, with a dot riding it.
 *   - Links: a wire from the knob to each lane, lit as it moves; a lane flashing as it reaches the end
 *     of its reach; chevrons running back along a lane that goes the other way.
 *   - The Demo: the knob turned by itself in Preview (swept, recalled to a place by a hand drawn as one,
 *     or wandering), drawn and never sent, never in an exported plug-in; a hand takes it over.
 */
import { macroSlotValue } from './macroLayout.js';

export const MACRO_DEMOS = Object.freeze(['off', 'sweep', 'recall', 'wander']);
export const MACRO_DEMO_LABELS = Object.freeze({ off: 'Off', sweep: 'Sweep', recall: 'Recall', wander: 'Wander' });

/** How long each thing lasts (ms). */
export const THROW_MS = 760;
export const FLASH_MS = 420;
export const TRAIL_MS = 320;
/** How long after the one above each lane follows, with Cascade on. */
export const CASCADE_MS = 90;
/** How long a lane reads as moving after it last moved. */
export const ACTIVE_MS = 380;
/** How long after a hand last let go before the Demo turns the knob again. */
export const DEMO_RESUME_MS = 2000;
/** The Sweep's lap, and the Recall hand's turn and hold. */
export const SWEEP_MS = 5200;
export const RECALL_TURN_MS = 520;
export const RECALL_HOLD_MS = 1300;
export const RECALL_SLOT_MS = RECALL_TURN_MS + RECALL_HOLD_MS;
/** The places the Recall hand turns the knob to, in turn, as a panel's scenes would. */
export const RECALL_PLACES = Object.freeze([0.2, 0.85, 0.5, 0.05, 0.7, 0.35]);
/** How many ticks round the ring. */
export const RING_TICKS = 21;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Macro section, each a known word or false. */
export function macroMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    ringGlow: on('ringGlow'),
    ringTicks: on('ringTicks'),
    turnTrail: on('turnTrail'),
    valueThrown: on('valueThrown'),
    laneFlow: on('laneFlow'),
    cascade: on('cascade'),
    reach: on('reach'),
    curveDot: on('curveDot'),
    wires: on('wires'),
    endFlash: on('endFlash'),
    reverseMarks: on('reverseMarks'),
    demo: MACRO_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const MACRO_MOTION_SWITCHES = Object.freeze([
  'ringGlow', 'ringTicks', 'turnTrail', 'valueThrown', 'laneFlow', 'cascade', 'reach', 'curveDot', 'wires', 'endFlash', 'reverseMarks',
]);
/** Whether any of it is on: a macro with none of it draws as it always has. */
export function macroMoves(motion) {
  return motion.demo !== 'off' || MACRO_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/**
 * The Recall demo's hand `t` ms in, from the knob at `base`: the place it turns to, where the knob is,
 * whether the hand still holds it (turning), and how long since it let go (below 0 while it holds).
 */
export function recallHandAt(t, base = 0.5) {
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / RECALL_SLOT_MS);
  const into = ms - k * RECALL_SLOT_MS;
  const from = k === 0 ? clamp01(num(base, 0.5)) : RECALL_PLACES[(k - 1) % RECALL_PLACES.length];
  const to = RECALL_PLACES[k % RECALL_PLACES.length];
  const holding = into < RECALL_TURN_MS;
  const value = holding ? from + (to - from) * easeInOut(into / RECALL_TURN_MS) : to;
  return { to, value, holding, sinceLetGo: into - RECALL_TURN_MS };
}

/** Where the Demo has the knob `t` ms after it began, from the knob at `base` (0..1). */
export function demoValueAt(kind, t, base = 0.5) {
  const ms = Math.max(0, num(t, 0));
  if (kind === 'sweep') {
    // From where the knob is, to one end, back to the other, a lap every SWEEP_MS: starting at
    // the phase whose value is the knob's own, so the Demo begins where the knob was.
    const start = Math.acos(Math.max(-1, Math.min(1, (0.5 - clamp01(num(base, 0.5))) / 0.5)));
    return clamp01(0.5 - 0.5 * Math.cos((ms / SWEEP_MS) * Math.PI * 2 + start));
  }
  if (kind === 'recall') return recallHandAt(ms, base).value;
  if (kind === 'wander') {
    const s = ms / 1000;
    return clamp01(0.5 + 0.26 * Math.sin(s * 0.9 + 0.4) + 0.12 * Math.sin(s * 2.3 + 1.7) + 0.05 * Math.sin(s * 5.1));
  }
  return null;
}

/** Whether the Demo turns the knob: not while a hand holds it, nor for a while after it let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- What was drawn a moment ago ---------------------------------------------------------------------------

/** The drawing's recent history with `(t, v)` added, keeping the last `keepMs`. */
export function pushHistory(history = [], t, v, keepMs = 900) {
  const out = history.filter((h) => t - h.t <= keepMs);
  if (!out.length || out[out.length - 1].v !== v || t - out[out.length - 1].t > 40) out.push({ t, v });
  return out;
}
/** What was drawn at time `t`, from the history (its first before it began, its last after). */
export function valueAt(history = [], t, fallback = 0) {
  if (!history.length) return fallback;
  if (t <= history[0].t) return history[0].v;
  for (let i = history.length - 1; i >= 0; i -= 1) {
    if (history[i].t <= t) {
      const next = history[i + 1];
      if (!next) return history[i].v;
      const f = (t - history[i].t) / Math.max(1e-6, next.t - history[i].t);
      return history[i].v + (next.v - history[i].v) * f;
    }
  }
  return history[history.length - 1].v;
}
/** The trail behind the pointer as `count` stretches of the turn, `{ a, b, alpha }`, the newest brightest. */
export function trailSegments(history = [], now, count = 6) {
  const out = [];
  for (let k = 0; k < count; k += 1) {
    const b = valueAt(history, now - (k * TRAIL_MS) / count);
    const a = valueAt(history, now - ((k + 1) * TRAIL_MS) / count);
    if (Math.abs(b - a) > 1e-4) out.push({ a, b, alpha: 0.7 * (1 - k / count) });
  }
  return out;
}

// --- The ring ---------------------------------------------------------------------------------------------

/** The ticks round the ring, each `{ v, lit }`: lit once the turn has passed it. */
export function ringTicks(value, count = RING_TICKS) {
  const v = clamp01(num(value, 0));
  return Array.from({ length: count }, (_, i) => {
    const at = i / (count - 1);
    return { v: at, lit: at <= v + 1e-6 };
  });
}
/** How bright the ring's glow is for a turn (0..1). */
export function glowOf(value) {
  return 0.15 + 0.85 * clamp01(num(value, 0));
}

// --- The lanes --------------------------------------------------------------------------------------------

/** How busy a lane is, `age` ms after it last moved (1 just now, 0 once still). */
export function activityAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= ACTIVE_MS ? 0 : 1 - a / ACTIVE_MS;
}
/** Where the light running along a lane's bar is (0..1 of the bar), going the way the lane moves. */
export function flowAt(t, dir = 1) {
  const p = (Math.max(0, num(t, 0)) / 700) % 1;
  return dir >= 0 ? p : 1 - p;
}
/** All a lane can reach as the knob goes from one end to the other: `{ lo, hi }`. */
export function reachOf(slot) {
  const a = macroSlotValue(0, slot);
  const b = macroSlotValue(1, slot);
  return { lo: Math.min(a, b), hi: Math.max(a, b) };
}
/** The curve a lane follows: `count + 1` points `{ x, y }`, x the knob, y the lane (both 0..1). */
export function curvePoints(slot, count = 24) {
  return Array.from({ length: count + 1 }, (_, i) => ({ x: i / count, y: macroSlotValue(i / count, slot) }));
}
/** Whether a lane went from inside its reach to an end of it (within a hair), between two values. */
export function reachedEnd(prev, next, reach) {
  const eps = 0.004;
  const atEnd = (v) => v <= reach.lo + eps || v >= reach.hi - eps;
  return reach.hi - reach.lo > eps * 2 && !atEnd(prev) && atEnd(next);
}
/** The flash over a lane reaching an end, `age` ms after (0..1). */
export function flashAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= FLASH_MS ? 0 : (1 - a / FLASH_MS) ** 2;
}
/** Where the chevrons on a lane that goes the other way are, running back along it (0..1 of a step). */
export function chevronShift(t) {
  return 1 - ((Math.max(0, num(t, 0)) / 900) % 1);
}
/** A value thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 20) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}
/** The knob's value as its readout says it, and as it is thrown: a whole number to 100. */
export function valueText(v) {
  return String(Math.round(clamp01(num(v, 0)) * 100));
}
/** A point along the wire from the knob to a lane, a gentle S from `a` to `b`, at `p` (0..1). */
export function wirePoint(a, b, p) {
  const t = clamp01(num(p, 0));
  const mx = (a.x + b.x) / 2;
  const u = 1 - t;
  const x = u ** 3 * a.x + 3 * u * u * t * mx + 3 * u * t * t * mx + t ** 3 * b.x;
  const y = u ** 3 * a.y + 3 * u * u * t * a.y + 3 * u * t * t * b.y + t ** 3 * b.y;
  return { x, y };
}
