/**
 * constellationMotion.js — the Constellation's motion, as numbers: the Components showcase's twenty-fifth
 * part (docs/design/component-presets.md, The Constellation). Pure: the renderer
 * (editor/ConstellationRenderer.svelte) asks it where a Demo's probe is, what the probe left behind, how
 * the stars twinkle, and how a flash or a thrown name looks some time after; nothing here is a value sent.
 *
 *   - Probe: its path left behind, fading; ripples as it travels; lines to every star, as heavy as each
 *     weighs in the blend; the star it recalls flashing as the recall changes.
 *   - Stars: twinkling, each at a pace of its own; each with a halo as big as its share of the blend; the
 *     recalled star's name thrown up as it is picked.
 *   - Output: a bar for each target along the foot, what it sends; light travelling the links.
 *   - The Demo: the probe drawn drifting over the map (drift), or carried from star to star by a hand
 *     drawn as one (tour), in Preview only, never a value sent, never in an exported plug-in; a hand that
 *     drags the probe or a star takes it over.
 */
import { wanderPos } from './constellationLayout.js';

export const CONSTELLATION_DEMOS = Object.freeze(['off', 'drift', 'tour']);
export const CONSTELLATION_DEMO_LABELS = Object.freeze({ off: 'Off', drift: 'Drift', tour: 'Tour' });

/** How long each thing lasts (ms). */
export const TRAIL_MS = 1400;
export const RIPPLE_MS = 900;
export const FLASH_MS = 520;
export const THROW_MS = 900;
/** How far (a share of the map) the probe goes between ripples. */
export const RIPPLE_STEP = 0.07;
/** How long after a hand last let go before the Demo moves the probe again. */
export const DEMO_RESUME_MS = 2000;
/** The Drift demo goes round its wander in this long. */
export const DRIFT_MS = 14000;
/** The Tour demo's hand carries the probe to a star, then rests there a while, before the next. */
export const TOUR_MOVE_MS = 900;
export const TOUR_REST_MS = 1300;
export const TOUR_SLOT_MS = TOUR_MOVE_MS + TOUR_REST_MS;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Constellation section, each a known word or false. */
export function constellationMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    probeTrail: on('probeTrail'),
    probeRipple: on('probeRipple'),
    blendLines: on('blendLines'),
    recallFlash: on('recallFlash'),
    twinkle: on('twinkle'),
    weightHalo: on('weightHalo'),
    nameThrown: on('nameThrown'),
    targetBars: on('targetBars'),
    linkPulse: on('linkPulse'),
    demo: CONSTELLATION_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const CONSTELLATION_MOTION_SWITCHES = Object.freeze([
  'probeTrail', 'probeRipple', 'blendLines', 'recallFlash', 'twinkle', 'weightHalo', 'nameThrown', 'targetBars', 'linkPulse',
]);
/** Whether any of it is on: a constellation with none of it draws as it always has. */
export function constellationMoves(motion) {
  return motion.demo !== 'off' || CONSTELLATION_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** The Drift demo's probe `t` ms in: the map's own wander, slower, from where it starts. */
export function driftAt(t) {
  return wanderPos((Math.max(0, num(t, 0)) / DRIFT_MS) % 1);
}

/**
 * The Tour demo's hand `t` ms in, over the `stars` (each `{ x, y }`), from the probe at `start`: where the
 * probe is, the star it is carried to (or rests on), and whether the hand still carries it.
 */
export function tourAt(t, stars = [], start = { x: 0.5, y: 0.5 }) {
  if (!stars.length) return { x: num(start.x, 0.5), y: num(start.y, 0.5), star: -1, carrying: false };
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / TOUR_SLOT_MS);
  const into = ms - k * TOUR_SLOT_MS;
  // A star that is not the one before: round the map, skipping by a few, so the hand crosses it.
  const order = (j) => (j * 2 + Math.floor(j / stars.length)) % stars.length;
  const to = stars[order(k)];
  const from = k === 0 ? start : stars[order(k - 1)];
  const carrying = into < TOUR_MOVE_MS;
  const f = carrying ? easeInOut(into / TOUR_MOVE_MS) : 1;
  // A gentle arc, not a straight line: the hand lifts it over the map.
  const arc = Math.sin(f * Math.PI) * 0.06;
  return { x: clamp01(from.x + (to.x - from.x) * f + arc), y: clamp01(from.y + (to.y - from.y) * f - arc), star: order(k), carrying };
}

/** Whether the Demo moves the probe: not while a hand drags the probe or a star, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Probe ----------------------------------------------------------------------------------------------

/** The probe's path with `p` added at `t`, keeping TRAIL_MS of it. */
export function pushTrail(trail = [], t, p) {
  const out = trail.filter((h) => t - h.t <= TRAIL_MS);
  const last = out[out.length - 1];
  if (!last || Math.hypot(p.x - last.x, p.y - last.y) > 0.004) out.push({ t, x: p.x, y: p.y });
  return out;
}
/** Whether the probe has gone far enough since the last ripple for another. */
export function rippleDue(from, p) {
  return !from || Math.hypot(num(p.x) - num(from.x), num(p.y) - num(from.y)) >= RIPPLE_STEP;
}
/** A ripple, a flash's ring, `age` ms after: `{ r, a }`, or null once gone. */
export function ringAt(age, ms = RIPPLE_MS, reach = 18) {
  const a = num(age, -1);
  if (a < 0 || a >= ms) return null;
  const p = a / ms;
  return { r: 4 + reach * easeOut(p), a: (1 - p) ** 1.5 };
}
/** A flash `age` ms after (0..1). */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}

// --- Stars ----------------------------------------------------------------------------------------------

/** How a star twinkles `t` ms in (each its own pace): a scale and a brightness. */
export function twinkleAt(t, i) {
  const ms = Math.max(0, num(t, 0));
  const pace = 0.0021 + 0.0009 * ((i * 7) % 5);
  const s = 0.5 + 0.5 * Math.sin(ms * pace + i * 1.7);
  return { scale: 0.85 + 0.35 * s, glow: 0.25 + 0.55 * s };
}
/** A name thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 18) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}

// --- Output ---------------------------------------------------------------------------------------------

/** Where the light along a link is (0..1 along it) `t` ms in, each link at its own offset. */
export function linkPulseAt(t, i) {
  return ((Math.max(0, num(t, 0)) / 1600 + i * 0.37) % 1);
}
