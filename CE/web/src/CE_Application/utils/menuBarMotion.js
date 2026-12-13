/**
 * menuBarMotion.js — the Menu Bar's motion, as numbers: the Components showcase's forty-eighth part
 * (docs/design/component-presets.md, The Menu Bar). Pure: the overlay (editor/MenuBarMotion.svelte) asks it
 * where the line under a title sits, how a flash or a ring looks some time after a menu opened, and which
 * title a Demo lights. Nothing here opens a menu or runs a row: the Demo's titles are drawn, and only a hand
 * or a key on the bar opens anything.
 *
 *   - Title: a line sliding along the bar to the title lit (the one under the pointer, the one the keys are
 *     on, the one whose menu is open), gone when none is; the title whose menu opens flashing; a ring
 *     spreading from it.
 *   - The Demo: the titles lit in turn (Tour), in Preview only, drawn, never in an exported plug-in. A hand on
 *     the bar takes it over, as does a title lit any other way; two seconds after, it carries on.
 */
import { flashAt, rippleAt, demoPlays, DEMO_RESUME_MS } from './tabMotion.js';

export { flashAt, rippleAt, demoPlays, DEMO_RESUME_MS };

export const MENU_BAR_DEMOS = Object.freeze(['off', 'tour']);
export const MENU_BAR_DEMO_LABELS = Object.freeze({ off: 'Off', tour: 'Tour' });

/** How long each thing takes (ms): a title the Tour lights is lit this long. */
export const TOUR_MS = 1100;
export const FLASH_MS = 560;
export const RIPPLE_MS = 720;
/** The line's thickness, and how far in from a title's sides it stops. */
export const LINE = 2;
export const LINE_INSET = 4;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);

/** The motion settings of a Menu Bar section, each a known word or false. */
export function menuBarMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    indicator: on('indicator'),
    titleFlash: on('titleFlash'),
    titleRipple: on('titleRipple'),
    demo: MENU_BAR_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const MENU_BAR_MOTION_SWITCHES = Object.freeze(['indicator', 'titleFlash', 'titleRipple']);
/** Whether any of it is on: a bar with none of it draws as it always has. */
export function menuBarMoves(motion) {
  return motion.demo !== 'off' || MENU_BAR_MOTION_SWITCHES.some((key) => motion[key]);
}

/** The line under title `rect` (in the bar's own pixels): along its foot, inset from its sides. */
export function lineUnder(rect) {
  const r = rect ?? { x: 0, y: 0, w: 0, h: 0 };
  const inset = Math.min(LINE_INSET, Math.max(0, (r.w - 8) / 2));
  return { x: r.x + inset, y: r.y + r.h - LINE - 1, w: Math.max(2, r.w - inset * 2), h: LINE };
}

/** The Demo's title `t` ms in: the first for a while, then each after it in turn. `ids` are those it may light. */
export function tourTitle(t, ids) {
  const list = Array.isArray(ids) ? ids : [];
  if (!list.length) return '';
  return list[Math.floor(Math.max(0, num(t, 0)) / TOUR_MS) % list.length];
}
