/**
 * spinnerMotion.js — the Number's and the Range's motion, as numbers: the Components showcase's fortieth
 * and forty-first parts (docs/design/component-presets.md, The Number and the Range). Pure: the overlay
 * (editor/SpinnerMotion.svelte, over the spinner's parts) asks it how a flash or a thrown change looks some
 * time after a step, where a bar puts the value (or the span) between Min and Max, and what a Demo sets;
 * nothing here is a value sent.
 *
 *   - Count: the field flashing as the value changes; the old number floating away the way the value went
 *     (up as it rises, down as it falls); the field's edge on that side glowing.
 *   - Step: the stepper the value went by (− or +) flashing; the change thrown up from the field, +1 or
 *     −3; a bar along the foot, filled to the value (a Number) or from low to high (a Range).
 *   - The Demo: the value counted up a few steps and back (count), or wandering a step or three either way
 *     (wander), in Preview only, drawn through a copy of the session, never sent, never in an exported
 *     plug-in. A Range's two ends move: count spreads them and closes them again, wander moves each.
 *     A hand on the spinner takes it over; two seconds after it lets go, it carries on.
 *
 * The text engine (utils/textEffects.js) cannot play on these fields: in Preview each is a native field a
 * hand can type a number into. So the Count group is drawn round the field, not on its letters.
 */

export const SPINNER_DEMOS = Object.freeze(['off', 'count', 'wander']);
export const SPINNER_DEMO_LABELS = Object.freeze({ off: 'Off', count: 'Count', wander: 'Wander' });

/** How long each thing takes (ms). */
export const STEP_FLASH_MS = 340;
export const THROW_MS = 760;
/** How long after a hand last let go before the Demo carries on. */
export const DEMO_RESUME_MS = 2000;
/** The Demo steps once in this long; Count goes this many steps up before it turns. */
export const DEMO_STEP_MS = 420;
export const COUNT_STEPS = 6;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Spinner section, each a known word or false. */
export function spinnerMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    fieldFlash: on('fieldFlash'),
    oldValue: on('oldValue'),
    riseGlow: on('riseGlow'),
    stepFlash: on('stepFlash'),
    deltaThrown: on('deltaThrown'),
    rangeBar: on('rangeBar'),
    demo: SPINNER_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const SPINNER_MOTION_SWITCHES = Object.freeze(['fieldFlash', 'oldValue', 'riseGlow', 'stepFlash', 'deltaThrown', 'rangeBar']);
/** Whether any of it is on: a spinner with none of it draws as it always has. */
export function spinnerMoves(motion) {
  return motion.demo !== 'off' || SPINNER_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- Step -----------------------------------------------------------------------------------------------

/** A stepper's flash `age` ms after a step (0..1). */
export function flashAt(age, ms = STEP_FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** The old number floating away `age` ms after a change, the way it went (`dir` 1 up, −1 down), or null. */
export function oldValueAt(age, dir = 1, travel = 14) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: (dir < 0 ? 1 : -1) * travel * easeOut(p), a: (1 - p) ** 1.5 };
}
/** A change thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 16) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.45 ? 1 : 1 - (p - 0.45) / 0.55 };
}
/** The change's words: "+1", "−3" (a true minus), with the step's decimals. */
export function deltaText(delta, step = 1) {
  const d = num(delta, 0);
  const places = Math.min(4, Math.max(0, (String(step).split('.')[1] ?? '').length));
  const body = Math.abs(d).toFixed(places);
  return `${d < 0 ? '−' : '+'}${body}`;
}
/** Where `value` sits between `min` and `max` (0..1). */
export function fractionOf(value, min, max) {
  const lo = num(min, 0);
  const hi = num(max, 1);
  return hi > lo ? clamp((num(value, lo) - lo) / (hi - lo), 0, 1) : 0;
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A step of −3..+3 other than 0, the same every time for the same `k`. */
function wanderStep(k) {
  const h = Math.abs(Math.sin((k + 1) * 91.7) * 43758.5453) % 1;
  const s = Math.floor(h * 6) - 3;
  return s >= 0 ? s + 1 : s;
}

/**
 * A Number's Demo value `t` ms in, from `start`, kept within `min`..`max` and on its `step`: Count goes up
 * COUNT_STEPS steps and back down, round again; Wander takes a step of one to three either way each time,
 * turning back at an end.
 */
export function demoValue(t, start, { min = 0, max = 100, step = 1 } = {}, demo = 'count') {
  const s = Math.max(1e-9, Math.abs(num(step, 1)));
  const lo = num(min, 0);
  const hi = Math.max(lo, num(max, 100));
  const from = clamp(num(start, lo), lo, hi);
  const k = Math.floor(Math.max(0, num(t, 0)) / DEMO_STEP_MS);
  const snap = (v) => clamp(Math.round((v - lo) / s) * s + lo, lo, hi);
  if (demo === 'wander') {
    let v = from;
    for (let j = 0; j < k; j += 1) {
      const d = wanderStep(j) * s;
      v = v + d > hi || v + d < lo ? v - d : v + d;
      v = clamp(v, lo, hi);
    }
    return snap(v);
  }
  // Count: up and down a few steps; if there is no room above, down and back.
  const n = COUNT_STEPS;
  const phase = k % (2 * n);
  const up = phase <= n ? phase : 2 * n - phase;
  const dir = from + n * s > hi ? -1 : 1;
  return snap(from + dir * up * s);
}

/**
 * A Range's Demo ends `t` ms in, from `start` and `end`: Count spreads them a step each way at a time and
 * closes them again; Wander moves each on its own. Low never passes high.
 */
export function demoRange(t, start, end, limits = {}, demo = 'count') {
  const lo = num(limits.min, 0);
  const hi = Math.max(lo, num(limits.max, 100));
  const a = clamp(Math.min(num(start, lo), num(end, hi)), lo, hi);
  const b = clamp(Math.max(num(start, lo), num(end, hi)), lo, hi);
  if (demo === 'wander') {
    const low = demoValue(t, a, { ...limits, min: lo, max: b }, 'wander');
    const high = demoValue(t + 7 * DEMO_STEP_MS, b, { ...limits, min: low, max: hi }, 'wander');
    return { start: low, end: Math.max(low, high) };
  }
  const low = demoValue(t, a, { ...limits, min: lo, max: a }, 'count');
  const high = demoValue(t, b, { ...limits, min: b, max: hi }, 'count');
  return { start: Math.min(low, high), end: Math.max(low, high) };
}

/** Whether the Demo plays: not while a hand is on the spinner, nor a while after it let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
