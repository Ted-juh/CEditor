/**
 * constraintMotion.js — the Constraint Cell's motion, as numbers: the Components showcase's thirty-second
 * part (docs/design/component-presets.md, The Constraint). Pure: the renderer
 * (editor/ConstraintRenderer.svelte) asks it what a Demo's hand does to the bars, which bars the rule
 * pushed and which way, and how a ghost, a flash or a delta looks some time after; nothing here is a value
 * sent.
 *
 *   - Rule: an arrow on each bar the rule moved, the way it went; for a sum, the members stacked to their
 *     total; light along the chain from the bar that moved; the rule's badge flashing as it acts.
 *   - Bars: each bar's height before a move left as a ghost, fading; the bar a hand drives glowing; each
 *     change written over its bar.
 *   - The Demo: a hand drawn as one dragging the first bar up and down, the others answering by the rule
 *     (drag), or taking each bar in turn (cycle), in Preview only, never a value sent, never in an exported
 *     plug-in; a hand that drags a bar takes it over.
 */
import { applyConstraint } from './constraintLayout.js';

export const CONSTRAINT_DEMOS = Object.freeze(['off', 'drag', 'cycle']);
export const CONSTRAINT_DEMO_LABELS = Object.freeze({ off: 'Off', drag: 'Drag', cycle: 'Cycle' });

/** How long each thing lasts (ms). */
export const PUSH_MS = 520;
export const GHOST_MS = 900;
export const FLASH_MS = 420;
export const CHAIN_MS = 480;
export const DELTA_MS = 760;
/** How long after a hand last let go before the Demo moves the bars again. */
export const DEMO_RESUME_MS = 2000;
/** The Drag demo: the first bar swung up and down, round in DRAG_MS. */
export const DRAG_MS = 3600;
/** The Cycle demo: a bar taken every SLOT_MS: reached for, dragged, let go. */
export const REACH_MS = 300;
export const MOVE_MS = 1500;
export const LET_GO_MS = 500;
export const SLOT_MS = REACH_MS + MOVE_MS + LET_GO_MS;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Constraint section, each a known word or false. */
export function constraintMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    pushArrows: on('pushArrows'),
    sumStack: on('sumStack'),
    chainPulse: on('chainPulse'),
    badgeFlash: on('badgeFlash'),
    ghosts: on('ghosts'),
    driverGlow: on('driverGlow'),
    deltas: on('deltas'),
    demo: CONSTRAINT_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const CONSTRAINT_MOTION_SWITCHES = Object.freeze(['pushArrows', 'sumStack', 'chainPulse', 'badgeFlash', 'ghosts', 'driverGlow', 'deltas']);
/** Whether any of it is on: a constraint with none of it draws as it always has. */
export function constraintMoves(motion) {
  return motion.demo !== 'off' || CONSTRAINT_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** The Drag demo `t` ms in, from `values` under `mode`: the bars, the bar the hand drives (the first). */
export function dragDemoAt(t, values = [], mode = 'sum', opts = {}) {
  if (!values.length) return { values: [], index: -1, holding: false };
  const ms = Math.max(0, num(t, 0));
  const from = clamp01(num(values[0], 0.5));
  // From where the first bar is, out and back: never a jump.
  const swing = 0.35 * Math.sin((2 * Math.PI * ms) / DRAG_MS);
  const target = clamp01(from + swing);
  return { values: applyConstraint(values, mode, 0, target, opts), index: 0, holding: true };
}

/**
 * The Cycle demo `t` ms in, from `values` under `mode`: each bar taken in turn, dragged to a new height and
 * let go, the next taken from where the last left them. The bars, the bar the hand is on (or -1 between),
 * and whether it holds it.
 */
export function cycleDemoAt(t, values = [], mode = 'sum', opts = {}) {
  const count = values.length;
  if (!count) return { values: [], index: -1, holding: false };
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / SLOT_MS);
  const into = ms - k * SLOT_MS;
  const goal = (j) => 0.2 + 0.6 * (((j * 37) % 11) / 10);
  let v = values.map((x) => clamp01(num(x, 0)));
  // Every slot before this one, played to its end (the values it left behind).
  for (let j = 0; j < Math.min(k, 512); j += 1) v = applyConstraint(v, mode, j % count, goal(j), opts);
  const index = k % count;
  if (into < REACH_MS) return { values: v, index, holding: false };
  const f = into < REACH_MS + MOVE_MS ? easeInOut((into - REACH_MS) / MOVE_MS) : 1;
  const from = v[index];
  const moved = applyConstraint(v, mode, index, from + (goal(k) - from) * f, opts);
  return { values: moved, index, holding: into < REACH_MS + MOVE_MS };
}

/** Whether the Demo moves the bars: not while a hand drags one, nor a while after it let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Rule -----------------------------------------------------------------------------------------------

/** The bars the rule moved between two sets of values, not counting the one driven: `{ i, dir }` (+1 up). */
export function pushedBy(before = [], after = [], driver = -1) {
  const out = [];
  for (let i = 0; i < after.length; i += 1) {
    if (i === driver || before[i] === undefined) continue;
    const d = num(after[i], 0) - num(before[i], 0);
    if (Math.abs(d) > 0.002) out.push({ i, dir: d > 0 ? 1 : -1 });
  }
  return out;
}
/** The members stacked to their total: each one's band `{ i, from, to }` (0..1 of the total), in order. */
export function stackOf(values = []) {
  const total = values.reduce((s, v) => s + Math.max(0, num(v, 0)), 0);
  if (total <= 0) return [];
  let at = 0;
  return values.map((v, i) => {
    const share = Math.max(0, num(v, 0)) / total;
    const band = { i, from: at, to: at + share };
    at += share;
    return band;
  });
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** How far light has run along the chain from the driver `age` ms after it moved (0..1), or -1 when done. */
export function chainAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= CHAIN_MS ? -1 : easeOut(a / CHAIN_MS);
}

// --- Bars -----------------------------------------------------------------------------------------------

/** How much of a ghost is left `age` ms after it was left (0..1). */
export function ghostAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= GHOST_MS ? 0 : (1 - a / GHOST_MS) ** 1.3;
}
/** A change written as it reads over its bar ("+12", "−5"), in hundredths, or '' for none. */
export function deltaText(d) {
  const v = Math.round(num(d, 0) * 100);
  return v === 0 ? '' : v > 0 ? `+${v}` : `−${Math.abs(v)}`;
}
/** A delta thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function deltaAt(age, rise = 12) {
  const a = num(age, -1);
  if (a < 0 || a >= DELTA_MS) return null;
  const p = a / DELTA_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}
