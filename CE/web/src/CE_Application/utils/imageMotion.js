/**
 * imageMotion.js — the Image's motion, as numbers: the Components showcase's forty-sixth part
 * (docs/design/component-presets.md, The Image). Pure: the overlay (editor/ImageMotion.svelte) asks it how
 * far the picture tilts toward a hand, where a Demo's hand is, and whether an Image with motion still folds
 * into the still scenery. Nothing here is a value sent: an Image sends nothing.
 *
 *   - Picture: drifting, slowly zooming and panning across (Drift); developing as the panel opens, from grey,
 *     soft and pale to itself (Develop); wiped on (Reveal).
 *   - Light: a sheen sweeping across now and then (Sheen); tilting toward the pointer with a glare where it
 *     is (Tilt).
 *   - The Demo: a hand drawn going round over the picture, tilting it as it goes (Look around), in Preview
 *     only, never in an exported plug-in. A real pointer over it takes over; two seconds after it leaves, it
 *     carries on.
 *
 * The drift, the sheen, the develop and the reveal are CSS on a copy of the picture the overlay draws in
 * place of the control's own; only the tilt and the Demo run a clock.
 */

export const IMAGE_DEMOS = Object.freeze(['off', 'look']);
export const IMAGE_DEMO_LABELS = Object.freeze({ off: 'Off', look: 'Look around' });

/** The furthest the picture tilts (degrees), how fast it follows, how long the Demo's hand takes round. */
export const TILT_DEG = 9;
export const TILT_TAU_MS = 90;
export const LOOK_MS = 4200;
export const DEMO_RESUME_MS = 2000;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);

/** The motion settings of an Image section, each a known word or false. */
export function imageMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    drift: on('drift'),
    develop: on('develop'),
    reveal: on('reveal'),
    sheen: on('sheen'),
    tilt: on('tilt'),
    demo: IMAGE_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const IMAGE_MOTION_SWITCHES = Object.freeze(['drift', 'develop', 'reveal', 'sheen', 'tilt']);
/** Whether any of it is on: an Image with none of it draws as it always has, and folds as it always has. */
export function imageMoves(motion) {
  return motion.demo !== 'off' || IMAGE_MOTION_SWITCHES.some((key) => motion[key]);
}
/** Whether the picture tilts: by a hand (Tilt), or by the Demo's. */
export function imageTilts(motion) {
  return motion.tilt || motion.demo === 'look';
}

/** Whether an Image has a picture to move: its fill's image on, with a source. */
export function imageHasPicture(control) {
  const fill = control?._children?.Background?._children?.Fill ?? {};
  return fill.imageEnabled !== false && String(fill.imageSrc ?? '').trim() !== '';
}

/**
 * The tilt for a hand at (`x`, `y`), each 0..1 across the picture: toward the hand (the near edge comes up),
 * and where the glare is. At the centre, flat.
 */
export function tiltFor(x, y, deg = TILT_DEG) {
  const dx = clamp(num(x, 0.5), 0, 1) - 0.5;
  const dy = clamp(num(y, 0.5), 0, 1) - 0.5;
  // `|| 0`: flat is 0, not -0, so a flat tilt is the same however it was reached.
  return { rx: -dy * 2 * deg || 0, ry: dx * 2 * deg || 0, gx: clamp(num(x, 0.5), 0, 1), gy: clamp(num(y, 0.5), 0, 1) };
}
/** One step of the tilt toward where it is going, `dt` ms on; there once within a hundredth of a degree. */
export function tiltStep(at, to, dt) {
  const k = 1 - Math.exp(-Math.max(0, num(dt, 0)) / TILT_TAU_MS);
  const step = (a, b) => { const n = a + (b - a) * k; return Math.abs(n - b) < 0.01 ? b : n; };
  return { rx: step(at.rx, to.rx), ry: step(at.ry, to.ry), gx: step(at.gx, to.gx), gy: step(at.gy, to.gy) };
}
export const FLAT = Object.freeze({ rx: 0, ry: 0, gx: 0.5, gy: 0.5 });

/** Where the Demo's hand is `t` ms in (0..1 across, 0..1 down): round an ellipse inside the picture. */
export function lookAt(t) {
  const a = (2 * Math.PI * Math.max(0, num(t, 0))) / LOOK_MS - Math.PI / 2;
  return { x: 0.5 + 0.34 * Math.cos(a), y: 0.5 + 0.3 * Math.sin(a) };
}

/** Whether the Demo plays: not while a real pointer is over it, nor a while after it left. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

/** The CSS transform of the picture's box for a tilt. */
export function tiltTransform(tilt) {
  const t = tilt ?? FLAT;
  return `perspective(700px) rotateX(${num(t.rx, 0).toFixed(2)}deg) rotateY(${num(t.ry, 0).toFixed(2)}deg)`;
}
