/**
 * orbitMotion.js — the Orbit's motion, as numbers: the Components showcase's twenty-third part
 * (docs/design/component-presets.md, The Orbit). Pure: the renderer (editor/OrbitRenderer.svelte) asks it
 * where a Demo puts the satellites, when one came round, where its output peaked, and how close two are;
 * nothing here is a value sent.
 *
 *   - Paths: each satellite's ring lit for a stretch behind it, the ring flashing as it comes round, the
 *     hub pulsing once a cycle, ticks round the edge lit as satellites pass them.
 *   - Output: a meter for each satellite at the edge (what it sends), a spark where its output peaks, the
 *     satellite's shadow on the axis its output is read from, a scope of each output over the last while.
 *   - Links: lines between satellites, brighter the closer they are; a flash where two line up.
 *   - The Demo: a hand drawn as one moving a satellite to a new orbit at a time (drag), or the whole
 *     orbit speeding up and slowing down (speed), in Preview only, never a value sent, never in an
 *     exported plug-in; a hand that drags a satellite takes it over.
 */
import { nodeAngle, nodeOutput } from './orbitLayout.js';

export const ORBIT_DEMOS = Object.freeze(['off', 'drag', 'speed']);
export const ORBIT_DEMO_LABELS = Object.freeze({ off: 'Off', drag: 'Drag', speed: 'Speed' });

/** How long each thing lasts (ms). */
export const LAP_MS = 520;
export const SPARK_MS = 560;
export const LINEUP_MS = 640;
export const TICK_MS = 420;
/** How far behind a satellite its ring is lit (degrees). */
export const ARC_DEG = 70;
/** How long a scope keeps. */
export const SCOPE_MS = 1600;
/** How many ticks round the edge. */
export const EDGE_TICKS = 36;
/** How long after a hand last let go before the Demo moves things again. */
export const DEMO_RESUME_MS = 2000;
/** The Drag demo's hand: it carries a satellite to its new orbit, then leaves it a while. */
export const DRAG_MOVE_MS = 800;
export const DRAG_HOLD_MS = 2000;
export const DRAG_SLOT_MS = DRAG_MOVE_MS + DRAG_HOLD_MS;
/** The Speed demo's swell: the orbit from slow to fast and back in this long. */
export const SPEED_LAP_MS = 8000;
/** How close two satellites' angles are to count as lined up (degrees). */
export const LINEUP_DEG = 6;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const frac = (v) => ((num(v, 0) % 1) + 1) % 1;
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of an Orbit section, each a known word or false. */
export function orbitMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    pathArc: on('pathArc'),
    lapFlash: on('lapFlash'),
    hubPulse: on('hubPulse'),
    edgeTicks: on('edgeTicks'),
    meters: on('meters'),
    peakSpark: on('peakSpark'),
    shadow: on('shadow'),
    scope: on('scope'),
    links: on('links'),
    lineUp: on('lineUp'),
    demo: ORBIT_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const ORBIT_MOTION_SWITCHES = Object.freeze(['pathArc', 'lapFlash', 'hubPulse', 'edgeTicks', 'meters', 'peakSpark', 'shadow', 'scope', 'links', 'lineUp']);
/** Whether any of it is on: an orbit with none of it draws as it always has. */
export function orbitMoves(motion) {
  return motion.demo !== 'off' || ORBIT_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A number in 0..1 from an integer, the same every time (a hash, not a random). */
function rng(n, salt = 0) {
  let h = (Math.imul(n | 0, 2654435761) ^ Math.imul(salt + 1, 40503)) >>> 0;
  h ^= h >>> 15; h = Math.imul(h, 2246822519) >>> 0; h ^= h >>> 13;
  return (h >>> 0) / 4294967296;
}

/**
 * The Drag demo `t` ms in, over the orbit's own `nodes`: the satellites as the Demo has them (each moved
 * in turn to a new orbit by a hand drawn as one, and left there), the one the hand holds (or -1), and how
 * long since it let go.
 */
export function dragDemoAt(t, nodes = []) {
  const count = nodes.length;
  if (!count) return { nodes: [], holding: -1, sinceLetGo: -1 };
  const ms = Math.max(0, num(t, 0));
  const slot = Math.floor(ms / DRAG_SLOT_MS);
  const into = ms - slot * DRAG_SLOT_MS;
  const k = slot % count;
  const place = (j) => ({ radius: 0.3 + 0.6 * rng(j, 1), angle: 360 * rng(j, 2) });
  // Where each satellite is: the place of its last move, or its own.
  const where = nodes.map((node, i) => {
    let last = slot - ((slot - i) % count + count) % count;
    if (last === slot) last -= count;
    return last >= 0 ? place(last) : { radius: node.radius, angle: node.angle };
  });
  const moving = into < DRAG_MOVE_MS;
  const from = where[k];
  const to = place(slot);
  const f = moving ? easeInOut(into / DRAG_MOVE_MS) : 1;
  // The shorter way round.
  const turn = ((to.angle - from.angle + 540) % 360) - 180;
  where[k] = { radius: from.radius + (to.radius - from.radius) * f, angle: from.angle + turn * f };
  return {
    nodes: nodes.map((node, i) => ({ ...node, radius: clamp01(where[i].radius), angle: where[i].angle })),
    holding: moving ? k : -1,
    sinceLetGo: into - DRAG_MOVE_MS,
  };
}

/**
 * The Speed demo's phase `t` ms in, at a `rate` of cycles a second, swelled from slow to fast and back:
 * the integral of the swelled rate, so the satellites never jump.
 */
export function speedPhaseAt(t, rate = 0.25) {
  const s = Math.max(0, num(t, 0)) / 1000;
  const r = Math.max(0, num(rate, 0.25));
  const lap = SPEED_LAP_MS / 1000;
  const w = (2 * Math.PI) / lap;
  return frac(r * (s - (0.8 / w) * Math.sin(w * s)) + 0);
}
/** How fast the Speed demo has it going `t` ms in, against its own rate (0.2..1.8). */
export function speedFactorAt(t) {
  return 1 - 0.8 * Math.cos((2 * Math.PI * Math.max(0, num(t, 0))) / SPEED_LAP_MS);
}

/** Whether the Demo moves things: not while a hand drags a satellite, nor a while after it let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Paths ----------------------------------------------------------------------------------------------

/** Whether a satellite going round `ratio` times a cycle came round its start between two phases. */
export function lapped(prev, phase, ratio) {
  const a = frac(num(ratio, 1) * num(prev, 0));
  const b = frac(num(ratio, 1) * num(phase, 0));
  return Math.abs(b - a) > 0.5;
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = LAP_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** The hub's pulse at a phase of the cycle (0..1): strongest as the cycle begins. */
export function hubPulseAt(phase) {
  const p = frac(phase);
  return p < 0.15 ? (1 - p / 0.15) ** 2 : 0;
}
/** The angle a satellite is at (degrees, 0..360), as it is drawn. */
export function angleOf(node, phase) {
  return ((nodeAngle(node, phase) % 360) + 360) % 360;
}
/** The stretch of its ring lit behind a satellite: from and to, in degrees, the way it goes. */
export function arcOf(node, phase) {
  const a = nodeAngle(node, phase);
  const back = num(node?.ratio, 1) >= 0 ? -ARC_DEG : ARC_DEG;
  return { from: a + back, to: a };
}
/** The edge's ticks a satellite is over now: their indices. */
export function ticksUnder(nodes, phase, count = EDGE_TICKS) {
  const step = 360 / count;
  const out = new Set();
  for (const node of nodes) if (node.enabled !== false) out.add(Math.round(angleOf(node, phase) / step) % count);
  return [...out];
}

// --- Output ---------------------------------------------------------------------------------------------

/** Whether the middle of three outputs is a peak (the top of a swing). */
export function isPeak(a, b, c) {
  return b > a + 1e-4 && b >= c && b > 0.6;
}
/** A spark `age` ms after a peak: `{ r, a }`, or null once gone. */
export function sparkAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= SPARK_MS) return null;
  const p = a / SPARK_MS;
  return { r: 4 + 12 * easeOut(p), a: (1 - p) ** 1.5 };
}
/** A satellite's output, as it sends it. */
export function outputOf(node, phase) {
  return node?.enabled === false ? 0 : nodeOutput(node, phase);
}
/** The scope's history with each output at `t` added, keeping the last SCOPE_MS. */
export function pushScope(history = [], t, outputs) {
  const out = history.filter((h) => t - h.t <= SCOPE_MS);
  if (!out.length || t - out[out.length - 1].t >= 30) out.push({ t, v: outputs.slice() });
  return out;
}

// --- Links ----------------------------------------------------------------------------------------------

/** How bright the line between two satellites is, by how close they are (0..1 of the orbit's radius). */
export function linkOf(a, b) {
  const d = Math.hypot(num(a?.x, 0) - num(b?.x, 0), num(a?.y, 0) - num(b?.y, 0));
  return clamp01(1 - d / 1.4);
}
/** The pairs of satellites lined up from the hub (their angles within LINEUP_DEG), as `i:j` keys. */
export function lineUps(nodes, phase) {
  const out = [];
  for (let i = 0; i < nodes.length; i += 1) {
    for (let j = i + 1; j < nodes.length; j += 1) {
      if (nodes[i].enabled === false || nodes[j].enabled === false) continue;
      const d = Math.abs(((angleOf(nodes[i], phase) - angleOf(nodes[j], phase) + 540) % 360) - 180);
      if (d <= LINEUP_DEG) out.push(`${i}:${j}`);
    }
  }
  return out;
}
