/**
 * shapeMotion.js — the Shape's motion, as numbers: the Components showcase's forty-third part
 * (docs/design/component-presets.md, The Shape). Pure: the renderer (editor/ShapeRenderer.svelte) asks it
 * which kind a Demo shows, and whether a Shape with motion still folds into the still scenery; nothing
 * here is a value sent: a Shape sends nothing.
 *
 *   - Line: the outline drawn on as the panel opens; its dashes marching round it; a bright trace running
 *     along it.
 *   - Body: turning slowly about its centre; rings of its outline spreading from it now and then; a glow
 *     breathing about it.
 *   - The Demo: the shape going through other kinds (a circle, a triangle, a hexagon, a star) and back to
 *     its own, in Preview only, drawn, never in an exported plug-in. A Shape takes no hand: changes written
 *     to it (a script) take it over; two seconds after the last, it carries on.
 *
 * The motion itself is CSS (stroke dashes along a path one long, transforms about the box's centre), so
 * the renderer runs no clock but the Demo's.
 */

export const SHAPE_DEMOS = Object.freeze(['off', 'morph']);
export const SHAPE_DEMO_LABELS = Object.freeze({ off: 'Off', morph: 'Morph' });

/** The Demo shows each kind this long; a write to the shape holds it this long after. */
export const MORPH_MS = 1400;
export const DEMO_RESUME_MS = 2000;
/** The kinds the Demo goes through after the shape's own. */
export const MORPH_KINDS = Object.freeze(['ellipse', 'triangle', 'hexagon', 'star']);

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);

/** The motion settings of a Shape section, each a known word or false. */
export function shapeMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    drawOn: on('drawOn'),
    dashMarch: on('dashMarch'),
    trace: on('trace'),
    spin: on('spin'),
    ripple: on('ripple'),
    glow: on('glow'),
    demo: SHAPE_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const SHAPE_MOTION_SWITCHES = Object.freeze(['drawOn', 'dashMarch', 'trace', 'spin', 'ripple', 'glow']);
/** Whether any of it is on: a shape with none of it draws as it always has, and folds as it always has. */
export function shapeMoves(motion) {
  return motion.demo !== 'off' || SHAPE_MOTION_SWITCHES.some((key) => motion[key]);
}
/** What is drawn along the outline wants one: a line drawn edge to edge has no closed outline to ripple. */
export function shapeHasOutline(kind) {
  return String(kind ?? 'rectangle') !== 'line';
}

/** The kind the Morph Demo shows `t` ms in, starting from the shape's own and coming back to it. */
export function morphKind(t, own = 'rectangle') {
  const kinds = [String(own || 'rectangle'), ...MORPH_KINDS.filter((k) => k !== own)];
  return kinds[Math.floor(Math.max(0, num(t, 0)) / MORPH_MS) % kinds.length];
}

/** Whether the Demo plays: not a while after something was written to the shape. */
export function demoPlays(now, releasedAt) {
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
