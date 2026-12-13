/**
 * wheelMotion.js — the pitch and mod wheels' motion, as numbers: the Components showcase's twelfth
 * part (docs/design/component-presets.md, The pitch and mod wheels). Pure: the renderer
 * (editor/RibbonRenderer.svelte) asks it what the wheel shows; nothing here is a value it sends.
 *
 * The two wheels are the Ribbon control in its wheel style (the pitch wheel bipolar and sprung to
 * centre, the mod wheel latching), and the plain touch strip is the same control, so all of this
 * reads the Ribbon section and plays on the strip where it fits.
 *
 *   - The wheel: its surface rolling with the value, a shudder as a sprung wheel snaps back to rest, a
 *     lift under the hand, a tick of light as it passes its rest.
 *   - Light: brighter the further from rest, a rail filled to the value, a lamp lit at rest, a ladder
 *     of LEDs.
 *   - Readout: the value in semitones of a bend range, or as MIDI says it; thrown up as a hand lets go.
 *   - Trace: an arc from rest to the value, echoes where it was, ticks along the slot.
 *   - The Demo: the wheel moves by itself in Preview (a vibrato, a swell, a sweep), drawn and never
 *     sent, never in an exported plug-in, until a hand takes it.
 */
import { normalizeReturnBehavior, restValueFor } from './returnToRest.js';

export const WHEEL_DEMOS = Object.freeze(['off', 'vibrato', 'swell', 'sweep', 'tap']);
export const WHEEL_DEMO_LABELS = Object.freeze({ off: 'Off', vibrato: 'Vibrato', swell: 'Swell', sweep: 'Sweep', tap: 'Tap' });
/**
 * The touch strip's own (the Components showcase's Touch strip, docs/design/component-presets.md): a
 * finger landing at a place, which a wheel cannot be. Touch rings spread from where it lands, a trail
 * follows it as it slides, a glow sits under it; the Tap demo lands a finger at one place after another.
 */
export const STRIP_ONLY = Object.freeze(['touchRings', 'fingerTrail', 'touchGlow']);
export const TOUCH_RING_MS = 560;
export const TRAIL_MS = 600;
/** The Tap demo: a finger down at each place TAP_DOWN_MS, a tap every TAP_MS. */
export const TAP_MS = 760;
export const TAP_DOWN_MS = 480;
export const TAP_PLACES = Object.freeze([0.25, 0.75, 0.5, 0.9, 0.12, 0.62, 0.38, 0.82]);
export const WHEEL_READOUTS = Object.freeze(['plain', 'semitones', 'midi']);
export const WHEEL_READOUT_LABELS = Object.freeze({ plain: 'As set', semitones: 'Semitones', midi: 'MIDI value' });

/** A hand let go: how long before the Demo takes the wheel again, and how long it eases back in. */
export const DEMO_RESUME_MS = 1500;
export const DEMO_BLEND_MS = 600;
export const SETTLE_MS = 520;
export const DETENT_MS = 280;
export const THROW_MS = 800;
export const ECHO_MS = 420;
export const ECHO_EVERY_MS = 60;
export const LIFT_MS = 140;
export const LIFT_SCALE = 1.06;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeInOut = (t) => (t < 0.5 ? 2 * t * t : 1 - (-2 * t + 2) ** 2 / 2);

/** The motion settings of a Ribbon section, each a known word or false. */
export function wheelMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    rollRidges: on('rollRidges'),
    settle: on('settle'),
    lift: on('lift'),
    detentTick: on('detentTick'),
    bendLight: on('bendLight'),
    fillRail: on('fillRail'),
    centreLamp: on('centreLamp'),
    ledLadder: on('ledLadder'),
    readoutUnit: WHEEL_READOUTS.includes(cfg?.readoutUnit) ? cfg.readoutUnit : 'plain',
    bendRange: Math.max(1, Math.min(48, Math.round(num(cfg?.bendRange, 2)))),
    throwValues: on('throwValues'),
    bendArc: on('bendArc'),
    echo: on('echo'),
    ticks: on('ticks'),
    touchRings: on('touchRings'),
    fingerTrail: on('fingerTrail'),
    touchGlow: on('touchGlow'),
    demo: WHEEL_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}

/** Whether any of it moves or draws: a wheel with none of it on draws as it always has. */
export function wheelMoves(motion) {
  return motion.demo !== 'off' || motion.readoutUnit !== 'plain'
    || ['rollRidges', 'settle', 'lift', 'detentTick', 'bendLight', 'fillRail', 'centreLamp', 'ledLadder',
      'throwValues', 'bendArc', 'echo', 'ticks', 'touchRings', 'fingerTrail', 'touchGlow'].some((key) => motion[key]);
}

/** Where the wheel rests (0..1), as its spring says; null for one that stays where it is left. */
export function wheelRest(cfg = {}) {
  const rest = restValueFor(normalizeReturnBehavior(cfg));
  return rest === null ? null : clamp01(rest);
}

/** How far the wheel is from where a bend starts: the centre on a bipolar wheel, else the bottom. */
export function bendOf(value, bipolar) {
  const v = clamp01(num(value, 0.5));
  return bipolar ? v * 2 - 1 : v;
}

/** The Demo's value `t` ms after it began (0..1). */
export function demoValue(kind, t) {
  const ms = Math.max(0, num(t, 0));
  switch (kind) {
    case 'vibrato': {
      // A wobble that swells in and out, as a player's hand does: 300 ms a wobble, 2.4 s a swell.
      const depth = 0.22 * (0.5 - 0.5 * Math.cos((2 * Math.PI * ms) / 2400));
      return clamp01(0.5 + depth * Math.sin((2 * Math.PI * ms) / 300));
    }
    case 'swell': return clamp01(0.5 - 0.5 * Math.cos((2 * Math.PI * ms) / 4000));
    case 'sweep': {
      const p = (ms % 3000) / 3000;
      return clamp01(easeInOut(p < 0.5 ? p * 2 : 2 - p * 2));
    }
    case 'tap': return TAP_PLACES[Math.floor(ms / TAP_MS) % TAP_PLACES.length];
    default: return null;
  }
}
/** Whether the Tap demo's finger is down `t` ms after it began. */
export function tapTouching(t) {
  return Math.max(0, num(t, 0)) % TAP_MS < TAP_DOWN_MS;
}
/** A ring from where a finger landed, `age` ms after: `{ r, a }` (r 0..1 of its reach), or null once gone. */
export function touchRingAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= TOUCH_RING_MS) return null;
  const p = a / TOUCH_RING_MS;
  return { r: 1 - (1 - p) ** 3, a: (1 - p) ** 1.5 };
}
/** The finger's trail with `v` at `t` added, keeping TRAIL_MS of it. */
export function pushTrail(trail = [], t, v) {
  const out = trail.filter((h) => t - h.t <= TRAIL_MS);
  const last = out[out.length - 1];
  if (!last || Math.abs(last.v - v) > 0.004) out.push({ t, v: clamp01(num(v, 0)) });
  return out;
}

/**
 * What the Demo shows at `now`, given when it began (`since`) and what the hand did: null while a hand
 * holds the wheel and for a moment after it lets go; then the Demo again, eased in from `from` (where
 * the hand left it, or where its spring took it).
 */
export function demoShown(kind, now, since, { held = false, releasedAt = -1, from = 0.5 } = {}) {
  if (!WHEEL_DEMOS.includes(kind) || kind === 'off' || held) return null;
  const t = num(now, 0);
  const path = demoValue(kind, t - num(since, 0));
  if (releasedAt < 0) return path;
  const after = t - releasedAt;
  if (after < DEMO_RESUME_MS) return null;
  const blend = Math.min(1, (after - DEMO_RESUME_MS) / DEMO_BLEND_MS);
  const eased = easeInOut(blend);
  return clamp01(num(from, 0.5) + (path - num(from, 0.5)) * eased);
}

/** The readout's words for a value (0..1), in a unit: as set, semitones of a bend range, or MIDI. */
export function readoutText(unit, value, { bipolar = false, bendRange = 2, precision = 2 } = {}) {
  const v = clamp01(num(value, 0.5));
  const signed = (n, digits) => {
    const text = Math.abs(n).toFixed(digits);
    if (Number(text) === 0) return (0).toFixed(digits);
    return `${n < 0 ? '−' : '+'}${text}`;
  };
  if (unit === 'semitones') return `${signed(bendOf(v, true) * bendRange, 1)} st`;
  if (unit === 'midi') {
    if (bipolar) {
      const bend = Math.max(-8192, Math.min(8191, Math.round(v * 16383) - 8192));
      return bend === 0 ? '0' : `${bend < 0 ? '−' : '+'}${Math.abs(bend)}`;
    }
    return String(Math.round(v * 127));
  }
  const p = Math.max(0, Math.round(num(precision, 2)));
  return (bipolar ? v * 2 - 1 : v).toFixed(p);
}

/** How far the notch shudders (px) `t` ms after a sprung wheel arrived at rest; null once still. */
export function settleOffset(t, amplitude = 3) {
  const ms = num(t, -1);
  if (ms < 0 || ms >= SETTLE_MS) return null;
  return amplitude * Math.exp(-ms / 140) * Math.sin((2 * Math.PI * ms) / 110);
}

/** Whether a wheel moving from `from` to `to` passed (or reached) its rest. */
export function crossedRest(from, to, rest) {
  if (rest === null || rest === undefined || from === null || from === undefined) return false;
  const a = num(from, 0) - rest;
  const b = num(to, 0) - rest;
  if (Math.abs(a) < 1e-4) return false;
  return a * b <= 0;
}

/** The tick of light passing rest, `t` ms after (0..1). */
export function detentAt(t) {
  const ms = num(t, -1);
  return ms < 0 || ms >= DETENT_MS ? 0 : (1 - ms / DETENT_MS) ** 2;
}

/** How big the wheel is drawn `t` ms into a lift (toward LIFT_SCALE held, back to 1 let go). */
export function liftScale(t, held) {
  const p = clamp01(num(t, LIFT_MS) / LIFT_MS);
  const eased = 1 - (1 - p) ** 3;
  return held ? 1 + (LIFT_SCALE - 1) * eased : LIFT_SCALE - (LIFT_SCALE - 1) * eased;
}

/** How bright the wheel is lit for its bend (0..1): the further from where a bend starts, the brighter. */
export function bendLightAt(value, bipolar) {
  return Math.abs(bendOf(value, bipolar));
}

/** Where the ticks along the slot are (0..1): a semitone each over a bend range, else eighths. */
export function ticksFor(bipolar, bendRange = 2) {
  const n = bipolar ? 2 * Math.max(1, Math.round(num(bendRange, 2))) : 8;
  return Array.from({ length: n + 1 }, (_, k) => k / n);
}

/** The tick nearest a value. */
export function nearestTick(ticks, value) {
  let best = 0;
  ticks.forEach((tick, i) => { if (Math.abs(tick - value) < Math.abs(ticks[best] - value)) best = i; });
  return best;
}

/** How many LEDs a ladder `length` px long holds, about 7 px apart. */
export function ledCount(length) {
  return Math.max(4, Math.floor(num(length, 100) / 7));
}

/** Whether LED `i` of `n` (0 at the bottom) is lit for a value: from the centre on a bipolar wheel. */
export function ledLit(i, n, value, bipolar) {
  const at = (i + 0.5) / n;
  const v = clamp01(num(value, 0));
  if (!bipolar) return at <= v;
  return v >= 0.5 ? at >= 0.5 && at <= v : at <= 0.5 && at >= v;
}

/** The echoes of where the wheel was: the samples `{ v, t }` of the last ECHO_MS, ECHO_EVERY_MS apart. */
export function echoesOf(samples, now) {
  const out = [];
  let last = -Infinity;
  for (const s of samples) {
    const age = now - s.t;
    if (age > ECHO_MS || age < 30) continue;
    if (s.t - last < ECHO_EVERY_MS) continue;
    last = s.t;
    out.push({ v: s.v, a: 1 - age / ECHO_MS });
  }
  return out;
}

/** A word thrown up: `{ dy, a }` `age` ms after, risen `rise` px, or null once gone. */
export function thrownAt(age, rise = 16, ms = THROW_MS) {
  const a = num(age, -1);
  if (a < 0 || a >= ms) return null;
  const p = a / ms;
  return { dy: -rise * (1 - (1 - p) ** 3), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}
