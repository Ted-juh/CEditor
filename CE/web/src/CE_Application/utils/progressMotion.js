/**
 * progressMotion.js — the Progress bar's motion, as numbers: the Components showcase's forty-second part,
 * the first of its layout controls' last group (docs/design/component-presets.md, The Progress bar). Pure:
 * the meter's renderer (editor/MeterRenderer.svelte), which draws a Progress bar, asks it where the marks
 * are and how a flash looks some time after the bar filled; the Preview surface asks it what level a Demo
 * shows. Nothing here is a value sent: a Progress bar sends nothing.
 *
 *   - Fill: stripes running along the fill; a light sweeping along it now and then.
 *   - Done: the bar flashing as it fills; a mark at each quarter, lit as the fill passes it; the percentage
 *     riding at the fill's end.
 *   - The Demo: the bar loading by itself, unevenly, holding full and starting again (load), or going a
 *     stage at a time (stages), in Preview only, as a meter's test signal is, never in an exported plug-in.
 *     A value given to the bar (a script, a binding) takes it over, as it does a meter's test signal.
 */

export const PROGRESS_DEMOS = Object.freeze(['off', 'load', 'stages']);
export const PROGRESS_DEMO_LABELS = Object.freeze({ off: 'Off', load: 'Load', stages: 'Stages' });

/** How long each thing takes (ms). */
export const DONE_FLASH_MS = 700;
export const LOAD_MS = 4800;
export const LOAD_HOLD_MS = 1200;
export const LOAD_RESET_MS = 500;
export const STAGE_MS = 1100;
export const STAGES = 4;
/** The marks along the bar: each quarter. */
export const MILESTONES = Object.freeze([0.25, 0.5, 0.75, 1]);

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);

/** The motion settings of a Progress section, each a known word or false. */
export function progressMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    stripes: on('stripes'),
    shimmer: on('shimmer'),
    doneFlash: on('doneFlash'),
    milestones: on('milestones'),
    percent: on('percent'),
    demo: PROGRESS_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const PROGRESS_MOTION_SWITCHES = Object.freeze(['stripes', 'shimmer', 'doneFlash', 'milestones', 'percent']);
/** Whether any of it is on: a bar with none of it draws as it always has. */
export function progressMoves(motion) {
  return motion.demo !== 'off' || PROGRESS_MOTION_SWITCHES.some((key) => motion[key]);
}

/** The flash `age` ms after the bar filled (0..1). */
export function doneFlashAt(age, ms = DONE_FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** The marks, each lit once the fill `pos` (0..1) has reached it. */
export function milestonesAt(pos) {
  const p = num(pos, 0);
  return MILESTONES.map((at) => ({ at, lit: p >= at - 1e-6 }));
}
/** The percentage's words at `pos`. */
export function percentText(pos) {
  return `${Math.round(clamp01(num(pos, 0)) * 100)}%`;
}

/**
 * The Demo's level `t` ms in (0..1). Load fills unevenly (faster, then a stall, then faster), holds full,
 * and starts again; Stages goes a quarter at a time and holds each.
 */
export function progressLevel(kind, t) {
  const ms = Math.max(0, num(t, 0));
  if (kind === 'stages') {
    const k = Math.floor(ms / STAGE_MS) % (STAGES + 2);
    return k > STAGES ? 0 : k / STAGES;
  }
  if (kind !== 'load') return 0;
  const cycle = LOAD_MS + LOAD_HOLD_MS + LOAD_RESET_MS;
  const at = ms % cycle;
  if (at >= LOAD_MS + LOAD_HOLD_MS) return 0;
  if (at >= LOAD_MS) return 1;
  const p = at / LOAD_MS;
  // Uneven: a quick start, a stall a little past the middle, a run to the end.
  const shaped = p < 0.4 ? p * 1.4 : p < 0.6 ? 0.56 + (p - 0.4) * 0.3 : 0.62 + (p - 0.6) * 0.95;
  return clamp01(shaped);
}
