/**
 * kineticMotion.js — the Kinetic's motion, as numbers: the Components showcase's twenty-fourth part
 * (docs/design/component-presets.md, The Kinetic). Pure: the renderer (editor/KineticRenderer.svelte) asks
 * it how the ball squashes, which wall it hit and where, how a ring or a flash looks some time after, and
 * how a Demo's own ball moves; nothing here is a value sent.
 *
 *   - Ball: squashed against the wall it hits and stretched along its flight; hotter the faster; ghosts of
 *     it left behind at intervals; an arrow for its velocity.
 *   - Walls: the wall it hits flashing where it hit; a ring spreading from the impact; the bounces counted.
 *   - Output: lines from the ball to the edges, where x and y are read; a meter of its speed; a lamp lit
 *     as the bounce gate fires.
 *   - The Demo: a ball of its own, flung by a hand drawn as one (fling) or falling as the box's gravity
 *     tips from side to side (tilt), in Preview only, never a value sent, never in an exported plug-in;
 *     a hand that flings the real ball takes it over.
 */
import { stepKinetic } from './kineticLayout.js';

export const KINETIC_DEMOS = Object.freeze(['off', 'fling', 'tilt']);
export const KINETIC_DEMO_LABELS = Object.freeze({ off: 'Off', fling: 'Fling', tilt: 'Tilt' });

/** How long each thing lasts (ms). */
export const FLASH_MS = 360;
export const RING_MS = 600;
export const GATE_MS = 160;
export const GHOST_EVERY_MS = 90;
export const GHOSTS = 5;
/** How long after a hand last let go before the Demo moves its ball again. */
export const DEMO_RESUME_MS = 2000;
/** The Fling demo's hand: it reaches for the ball, carries it, throws it, then lets it fly a while. */
export const FLING_REACH_MS = 300;
export const FLING_CARRY_MS = 420;
export const FLING_FLY_MS = 2600;
export const FLING_SLOT_MS = FLING_REACH_MS + FLING_CARRY_MS + FLING_FLY_MS;
/** The Tilt demo's box tips from one side to the other and back in this long, this far (radians). */
export const TILT_MS = 6000;
export const TILT_MAX = 1.1;
export const TILT_GRAVITY = 2.2;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Kinetic section, each a known word or false. */
export function kineticMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    squash: on('squash'),
    speedGlow: on('speedGlow'),
    ghosts: on('ghosts'),
    velocityArrow: on('velocityArrow'),
    wallFlash: on('wallFlash'),
    impactRing: on('impactRing'),
    bounceCount: on('bounceCount'),
    crosshair: on('crosshair'),
    speedMeter: on('speedMeter'),
    gateLamp: on('gateLamp'),
    demo: KINETIC_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const KINETIC_MOTION_SWITCHES = Object.freeze([
  'squash', 'speedGlow', 'ghosts', 'velocityArrow', 'wallFlash', 'impactRing', 'bounceCount', 'crosshair', 'speedMeter', 'gateLamp',
]);
/** Whether any of it is on: a kinetic with none of it draws as it always has. */
export function kineticMoves(motion) {
  return motion.demo !== 'off' || KINETIC_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A number in 0..1 from an integer, the same every time (a hash, not a random). */
function rng(n, salt = 0) {
  let h = (Math.imul(n | 0, 2654435761) ^ Math.imul(salt + 1, 40503)) >>> 0;
  h ^= h >>> 15; h = Math.imul(h, 2246822519) >>> 0; h ^= h >>> 13;
  return (h >>> 0) / 4294967296;
}

/**
 * The Fling demo's hand `t` ms in: where it is, whether it holds the ball, and the throw it is making.
 * Each slot it reaches for the ball (from where it was), carries it along a short arc, and throws it
 * the way the arc went; the ball then flies on its own (the physics, stepped by the renderer).
 */
export function flingHandAt(t) {
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / FLING_SLOT_MS);
  const into = ms - k * FLING_SLOT_MS;
  const angle = rng(k, 1) * Math.PI * 2;
  const speed = 0.8 + 0.7 * rng(k, 2);
  const throwV = { vx: Math.cos(angle) * speed, vy: Math.sin(angle) * speed };
  const phase = into < FLING_REACH_MS ? 'reach' : into < FLING_REACH_MS + FLING_CARRY_MS ? 'carry' : 'fly';
  const carry = phase === 'carry' ? (into - FLING_REACH_MS) / FLING_CARRY_MS : phase === 'fly' ? 1 : 0;
  return { slot: k, phase, reach: phase === 'reach' ? into / FLING_REACH_MS : 1, carry, throwV, sinceThrow: into - FLING_REACH_MS - FLING_CARRY_MS };
}

/** Where the Fling demo's hand carries the ball: from `from`, along the throw, eased (0..1 of the carry). */
export function carriedTo(from, throwV, carry) {
  const reach = 0.12 * easeOut(clamp01(num(carry, 0)));
  const sp = Math.hypot(throwV.vx, throwV.vy) || 1;
  return { x: clamp01(from.x + (throwV.vx / sp) * reach), y: clamp01(from.y + (throwV.vy / sp) * reach) };
}

/** The Tilt demo's gravity `t` ms in: the box tipping from side to side, as a pull `{ gx, gy }` (gy down). */
export function tiltAt(t) {
  const a = TILT_MAX * Math.sin((Math.max(0, num(t, 0)) / TILT_MS) * Math.PI * 2);
  return { angle: a, gx: TILT_GRAVITY * Math.sin(a), gy: TILT_GRAVITY * Math.cos(a) };
}

/** One step of a Demo's ball, under an extra sideways pull `gx` (the Tilt's) on top of the physics. */
export function demoStep(state, dt, params, gx = 0) {
  const h = Math.max(0, Math.min(0.05, num(dt, 0)));
  return stepKinetic({ ...state, vx: num(state?.vx, 0) + num(gx, 0) * h }, h, params);
}

/** Whether the Demo moves its ball: not while a hand flings the real one, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- The ball and the walls -----------------------------------------------------------------------------

/** The wall a ball at (x, y) just hit: 'left', 'right', 'top', 'bottom', or '' (y is up: 1 is the top). */
export function wallOf(state, eps = 0.03) {
  const x = num(state?.x, 0.5);
  const y = num(state?.y, 0.5);
  const d = [['left', x], ['right', 1 - x], ['bottom', y], ['top', 1 - y]].sort((a, b) => a[1] - b[1])[0];
  return d[1] <= eps ? d[0] : '';
}
/** How the ball is squashed: along its flight stretched, against a wall it just hit flattened. */
export function squashOf(state, speed, wall = '', age = Infinity) {
  const vx = num(state?.vx, 0);
  const vy = num(state?.vy, 0);
  const stretch = 1 + 0.35 * clamp01(num(speed, 0));
  let angle = (Math.atan2(-vy, vx) * 180) / Math.PI;
  let sx = stretch;
  let sy = 1 / Math.sqrt(stretch);
  const a = num(age, Infinity);
  if (wall && a < 120) {
    const k = 1 - a / 120;
    angle = wall === 'left' || wall === 'right' ? 0 : 90;
    sx = 1 - 0.35 * k;
    sy = 1 + 0.25 * k;
  }
  return { angle, sx, sy };
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** A ring from an impact, `age` ms after: `{ r, a }`, or null once gone. */
export function ringAt(age, reach = 22) {
  const a = num(age, -1);
  if (a < 0 || a >= RING_MS) return null;
  const p = a / RING_MS;
  return { r: 3 + reach * easeOut(p), a: (1 - p) ** 1.5 };
}
/** How hot the ball looks at a speed (0..1): its glow's spread and how white its core. */
export function heatOf(speed) {
  const s = clamp01(num(speed, 0));
  return { glow: 6 + 14 * s, white: s * s };
}
/** The ghosts to keep: the newest `count`, one every `every` ms. */
export function pushGhost(ghosts = [], t, point, every = GHOST_EVERY_MS, count = GHOSTS) {
  const last = ghosts[ghosts.length - 1];
  if (last && t - last.t < every) return ghosts;
  return [...ghosts, { t, x: point.x, y: point.y }].slice(-count);
}
