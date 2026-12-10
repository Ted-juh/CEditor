/**
 * timbreMotion.js — the Timbre Space's motion, as numbers: the Components showcase's twenty-sixth part
 * (docs/design/component-presets.md, The Timbre). Pure: the renderer (editor/TimbreRenderer.svelte) asks
 * it where a Demo's puck is, what the puck left behind, which anchor leads the blend, and how a ring, a
 * flash or a thrown name looks some time after; nothing here is a value sent.
 *
 *   - Puck: its path left behind, fading; ripples as it travels; its glow tinted by the blend of the
 *     anchors' colours; lines to the axes where its two perceptual directions are read.
 *   - Anchors: a line from the puck to each anchor, as heavy as it weighs; each anchor swelling with its
 *     share; the leading anchor's name thrown up as it takes the lead.
 *   - Output: a bar for each target, what the pad sends; a ring round the puck divided between the
 *     anchors by their weights.
 *   - The Demo: the puck drawn wandering over the pad from where it sits (wander), or carried from anchor
 *     to anchor by a hand drawn as one (visit), in Preview only, never a value sent, never in an exported
 *     plug-in; a hand that drags the puck or an anchor takes it over.
 */

export const TIMBRE_DEMOS = Object.freeze(['off', 'wander', 'visit']);
export const TIMBRE_DEMO_LABELS = Object.freeze({ off: 'Off', wander: 'Wander', visit: 'Visit' });

/** How long each thing lasts (ms). */
export const TRAIL_MS = 1400;
export const RIPPLE_MS = 900;
export const THROW_MS = 900;
/** How far (a share of the pad) the puck goes between ripples. */
export const RIPPLE_STEP = 0.07;
/** How long after a hand last let go before the Demo moves the puck again. */
export const DEMO_RESUME_MS = 2000;
/** The Wander demo's two periods, across and up, and how far it reaches from the middle. */
export const WANDER_X_MS = 7000;
export const WANDER_Y_MS = 5200;
export const WANDER_REACH = 0.38;
/** The Visit demo's hand carries the puck to an anchor, then rests it there a while, before the next. */
export const VISIT_MOVE_MS = 900;
export const VISIT_REST_MS = 1200;
export const VISIT_SLOT_MS = VISIT_MOVE_MS + VISIT_REST_MS;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Timbre section, each a known word or false. */
export function timbreMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    puckTrail: on('puckTrail'),
    puckRipple: on('puckRipple'),
    puckTint: on('puckTint'),
    crosshair: on('crosshair'),
    weightLines: on('weightLines'),
    anchorSwell: on('anchorSwell'),
    nameThrown: on('nameThrown'),
    targetBars: on('targetBars'),
    blendRing: on('blendRing'),
    demo: TIMBRE_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const TIMBRE_MOTION_SWITCHES = Object.freeze([
  'puckTrail', 'puckRipple', 'puckTint', 'crosshair', 'weightLines', 'anchorSwell', 'nameThrown', 'targetBars', 'blendRing',
]);
/** Whether any of it is on: a pad with none of it draws as it always has. */
export function timbreMoves(motion) {
  return motion.demo !== 'off' || TIMBRE_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/**
 * The Wander demo's puck `t` ms in: a slow figure over the pad, starting where the puck sits (`from`), so
 * the Demo never jumps it.
 */
export function wanderAt(t, from = { x: 0.5, y: 0.5 }) {
  const ms = Math.max(0, num(t, 0));
  const phase = (v) => Math.asin(Math.max(-1, Math.min(1, (num(v, 0.5) - 0.5) / WANDER_REACH)));
  const px = phase(from.x);
  const py = phase(from.y);
  return {
    x: clamp01(0.5 + WANDER_REACH * Math.sin(px + (2 * Math.PI * ms) / WANDER_X_MS)),
    y: clamp01(0.5 + WANDER_REACH * Math.sin(py + (2 * Math.PI * ms) / WANDER_Y_MS)),
  };
}

/**
 * The Visit demo's hand `t` ms in, over the `anchors` (each `{ x, y }`), from the puck at `start`: where
 * the puck is, the anchor it is carried to (or rests on), and whether the hand still carries it. Each
 * anchor in turn, round the pad.
 */
export function visitAt(t, anchors = [], start = { x: 0.5, y: 0.5 }) {
  if (!anchors.length) return { x: num(start.x, 0.5), y: num(start.y, 0.5), anchor: -1, carrying: false };
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / VISIT_SLOT_MS);
  const into = ms - k * VISIT_SLOT_MS;
  const to = anchors[k % anchors.length];
  const from = k === 0 ? start : anchors[(k - 1) % anchors.length];
  const carrying = into < VISIT_MOVE_MS;
  const f = carrying ? easeInOut(into / VISIT_MOVE_MS) : 1;
  const arc = Math.sin(f * Math.PI) * 0.05;
  return { x: clamp01(from.x + (to.x - from.x) * f + arc), y: clamp01(from.y + (to.y - from.y) * f + arc), anchor: k % anchors.length, carrying };
}

/** Whether the Demo moves the puck: not while a hand drags the puck or an anchor, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Puck -----------------------------------------------------------------------------------------------

/** The puck's path with `p` added at `t`, keeping TRAIL_MS of it. */
export function pushTrail(trail = [], t, p) {
  const out = trail.filter((h) => t - h.t <= TRAIL_MS);
  const last = out[out.length - 1];
  if (!last || Math.hypot(p.x - last.x, p.y - last.y) > 0.006) out.push({ t, x: p.x, y: p.y });
  return out;
}
/** Whether the puck has gone far enough since the last ripple for another. */
export function rippleDue(from, p) {
  return !from || Math.hypot(num(p.x) - num(from.x), num(p.y) - num(from.y)) >= RIPPLE_STEP;
}
/** A ripple `age` ms after: `{ r, a }`, or null once gone. */
export function ringAt(age, ms = RIPPLE_MS, reach = 20) {
  const a = num(age, -1);
  if (a < 0 || a >= ms) return null;
  const p = a / ms;
  return { r: 6 + reach * easeOut(p), a: (1 - p) ** 1.5 };
}
/** The blend of the anchors' colours by their weights: `[r, g, b]` (0..255), from `[r, g, b]` each. */
export function blendColour(colours = [], weights = []) {
  let sum = 0;
  const out = [0, 0, 0];
  colours.forEach((c, i) => {
    const w = Math.max(0, num(weights[i], 0));
    sum += w;
    for (let k = 0; k < 3; k += 1) out[k] += w * num(c?.[k], 0);
  });
  return sum > 0 ? out.map((v) => Math.round(v / sum)) : [255, 255, 255];
}

// --- Anchors --------------------------------------------------------------------------------------------

/** The anchor that leads the blend (the heaviest), or -1 with none. */
export function leaderOf(weights = []) {
  let best = -1;
  let w = -Infinity;
  weights.forEach((v, i) => { if (num(v, 0) > w) { w = num(v, 0); best = i; } });
  return best;
}
/** A name thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 18) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}

// --- Output ---------------------------------------------------------------------------------------------

/**
 * The ring round the puck divided between the anchors by their weights: each anchor's stretch, as
 * `{ i, from, to }` in degrees clockwise from the top, the heaviest first, a hair between them.
 */
export function ringSegments(weights = [], gap = 4) {
  const total = weights.reduce((s, w) => s + Math.max(0, num(w, 0)), 0);
  if (total <= 0) return [];
  const order = weights.map((w, i) => ({ i, w: Math.max(0, num(w, 0)) / total })).filter((s) => s.w > 0.005).sort((a, b) => b.w - a.w);
  const out = [];
  let at = 0;
  for (const s of order) {
    const span = 360 * s.w;
    const g = order.length > 1 ? Math.min(gap, span / 3) : 0;
    out.push({ i: s.i, from: at + g / 2, to: at + span - g / 2 });
    at += span;
  }
  return out;
}
