/**
 * frameMotion.js — the Group's and the Container's motion, as numbers: the Components showcase's forty-seventh
 * part, the last of its layout controls (docs/design/component-presets.md, The Group and the Container).
 * Pure: the overlay (editor/FrameMotion.svelte) asks it how the brackets and the light look, when each child
 * arrives, and which child a Demo has in its light. Nothing here is a value sent: a Group or a Container sends
 * nothing of its own, and what is inside sends only as a hand uses it.
 *
 *   - Frame: a light running round the border (Trace); brackets drawn in at the corners as the panel opens
 *     (Brackets); the border glowing, breathing (Glow); the frame lit while a hand is on something inside it
 *     (Lit).
 *   - Inside: what it holds arriving one after another as the panel opens (Cascade).
 *   - The Demo: a light going from one control inside to the next (Spotlight), in Preview only, never in an
 *     exported plug-in. A hand inside takes it over; two seconds after it lets go, it carries on.
 *
 * Shared by both types through one section, `Frame`, since a Group is a Container with a title.
 */

export const FRAME_DEMOS = Object.freeze(['off', 'spotlight']);
export const FRAME_DEMO_LABELS = Object.freeze({ off: 'Off', spotlight: 'Spotlight' });

/** How long each thing takes (ms). */
export const CASCADE_STEP_MS = 80;
export const CASCADE_MS = 420;
export const CASCADE_DELAY_MS = 150;
export const LIT_FADE_MS = 600;
export const SPOT_MS = 1300;
export const DEMO_RESUME_MS = 2000;
/** The brackets' arms: a fraction of the shorter side, within these. */
export const BRACKET_MIN = 8;
export const BRACKET_MAX = 22;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);

/** The motion settings of a Frame section, each a known word or false. */
export function frameMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    trace: on('trace'),
    brackets: on('brackets'),
    glow: on('glow'),
    lit: on('lit'),
    cascade: on('cascade'),
    demo: FRAME_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const FRAME_MOTION_SWITCHES = Object.freeze(['trace', 'brackets', 'glow', 'lit', 'cascade']);
/** What plays on what it holds: wants something inside. */
export const FRAME_INSIDE = Object.freeze(['cascade']);
/** Whether any of it is on: a frame with none of it draws as it always has. */
export function frameMoves(motion) {
  return motion.demo !== 'off' || FRAME_MOTION_SWITCHES.some((key) => motion[key]);
}

/** How long the brackets' arms are for a box `w` by `h`. */
export function bracketArm(w, h) {
  return Math.max(BRACKET_MIN, Math.min(BRACKET_MAX, Math.min(num(w, 0), num(h, 0)) * 0.18));
}
/** The four brackets as SVG paths, inset `inset` from a box `w` by `h`, each an L from its corner. */
export function bracketPaths(w, h, inset = 3) {
  const a = bracketArm(w, h);
  const i = num(inset, 3);
  const r = num(w, 0) - i;
  const b = num(h, 0) - i;
  return [
    `M ${i} ${i + a} V ${i} H ${i + a}`,
    `M ${r - a} ${i} H ${r} V ${i + a}`,
    `M ${r} ${b - a} V ${b} H ${r - a}`,
    `M ${i + a} ${b} H ${i} V ${b - a}`,
  ];
}

/** When the `index`th of what it holds starts to arrive (ms after the panel opens). */
export function cascadeDelay(index) {
  return CASCADE_DELAY_MS + Math.max(0, Math.round(num(index, 0))) * CASCADE_STEP_MS;
}
/** The order things arrive in: top to bottom, then left to right, as a reader meets them. */
export function readingOrder(boxes) {
  return boxes.map((box, i) => ({ box, i }))
    .sort((p, q) => (Math.abs(p.box.y - q.box.y) > 6 ? p.box.y - q.box.y : p.box.x - q.box.x))
    .map((p) => p.i);
}

/** The frame's light `age` ms after a hand let go (0..1); 1 while one is on it. */
export function litAt(held, age) {
  if (held) return 1;
  const a = num(age, -1);
  return a < 0 || a >= LIT_FADE_MS ? 0 : 1 - a / LIT_FADE_MS;
}

/** Which of `count` things the Spotlight has in its light `t` ms in, starting from the first. */
export function spotIndex(t, count) {
  const n = Math.max(1, Math.round(num(count, 1)));
  return Math.floor(Math.max(0, num(t, 0)) / SPOT_MS) % n;
}

/** Whether the Demo plays: not while a hand is on what it holds, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
