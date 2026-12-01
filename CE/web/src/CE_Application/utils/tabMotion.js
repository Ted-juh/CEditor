/**
 * tabMotion.js — the Tab container's motion, as numbers: the Components showcase's forty-fourth part
 * (docs/design/component-presets.md, The Tab container). Pure: the overlay (editor/TabMotion.svelte) asks it
 * where the indicator sits, how a flash, a ring or a name looks some time after the page changed, which way
 * the page comes in, and which page a Demo shows. Nothing here is a value sent: the Demo's pages are drawn,
 * and only a hand on a tab (or a binding) changes the page that is sent.
 *
 *   - Strip: a bar sliding along the strip to the tab now showing; the new tab flashing; a ring spreading
 *     from it.
 *   - Page: the page sliding in from the side it went; fading in; its name thrown up over it; a dot per page
 *     along the page's foot, the one showing drawn long.
 *   - The Demo: the pages in turn (Tour), in Preview only, drawn, never in an exported plug-in. A hand on the
 *     container takes it over; two seconds after it lets go, or after the page it chose, it carries on from
 *     there.
 */

export const TAB_DEMOS = Object.freeze(['off', 'tour']);
export const TAB_DEMO_LABELS = Object.freeze({ off: 'Off', tour: 'Tour' });

/** How long each thing takes (ms). */
export const TOUR_MS = 1800;
export const DEMO_RESUME_MS = 2000;
export const FLASH_MS = 560;
export const RIPPLE_MS = 720;
export const PAGE_MS = 360;
export const THROW_MS = 950;
/** The indicator's thickness, and how far in from a tab's sides it stops. */
export const INDICATOR = 3;
export const INDICATOR_INSET = 6;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);

/** The motion settings of a Tab container section, each a known word or false. */
export function tabMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    indicator: on('indicator'),
    tabFlash: on('tabFlash'),
    tabRipple: on('tabRipple'),
    pageSlide: on('pageSlide'),
    pageFade: on('pageFade'),
    nameThrown: on('nameThrown'),
    pageDots: on('pageDots'),
    demo: TAB_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const TAB_MOTION_SWITCHES = Object.freeze(['indicator', 'tabFlash', 'tabRipple', 'pageSlide', 'pageFade', 'nameThrown', 'pageDots']);
/** What plays on the strip; what plays as the page changes. */
export const TAB_STRIP_SWITCHES = Object.freeze(['indicator', 'tabFlash', 'tabRipple']);
export const TAB_PAGE_SWITCHES = Object.freeze(['pageSlide', 'pageFade', 'nameThrown', 'pageDots']);
/** Whether any of it is on: a container with none of it draws as it always has. */
export function tabMoves(motion) {
  return motion.demo !== 'off' || TAB_MOTION_SWITCHES.some((key) => motion[key]);
}

/** A flash `age` ms after the page changed (0..1). */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** A ring `age` ms after: how far it has spread (px past the tab) and how much of it is left. */
export function rippleAt(age, ms = RIPPLE_MS) {
  const a = num(age, -1);
  if (a < 0 || a >= ms) return null;
  const p = a / ms;
  return { grow: 10 * (1 - (1 - p) ** 2), a: 0.75 * (1 - p) };
}
/** The page's name `age` ms after: how far it has risen and how much of it is left. */
export function thrownAt(age, ms = THROW_MS) {
  const a = num(age, -1);
  if (a < 0 || a >= ms) return null;
  const p = a / ms;
  return { dy: -18 * (1 - (1 - p) ** 2), a: p < 0.15 ? p / 0.15 : (1 - p) / 0.85 };
}

/** Which way a page change went: +1 on to a later page, -1 back to an earlier one, 0 for none. */
export function pageDirection(from, to) {
  const d = num(to, 0) - num(from, 0);
  return d > 0 ? 1 : d < 0 ? -1 : 0;
}
/**
 * Where the page starts as it comes in: from the side it went, along the strip's direction (pages side by
 * side under a strip along the top or the foot, stacked beside one down a side).
 */
export function slideFrom(dir, vertical, pageW, pageH) {
  const along = vertical ? num(pageH, 0) : num(pageW, 0);
  const d = Math.min(48, Math.max(12, along * 0.2)) * Math.sign(num(dir, 0));
  return vertical ? { x: 0, y: d } : { x: d, y: 0 };
}

/**
 * The indicator under tab `rect`: a bar along the tab's side facing the page (its foot under a strip along
 * the top, its head over one along the foot, its inner side beside one down a side).
 */
export function indicatorRect(rect, edge = 'top') {
  const r = rect ?? { x: 0, y: 0, w: 0, h: 0 };
  const inset = Math.min(INDICATOR_INSET, Math.max(0, (r.w - 8) / 2));
  const insetV = Math.min(INDICATOR_INSET, Math.max(0, (r.h - 8) / 2));
  switch (edge) {
    case 'bottom': return { x: r.x + inset, y: r.y + 1, w: Math.max(2, r.w - inset * 2), h: INDICATOR };
    case 'left': return { x: r.x + r.w - INDICATOR - 1, y: r.y + insetV, w: INDICATOR, h: Math.max(2, r.h - insetV * 2) };
    case 'right': return { x: r.x + 1, y: r.y + insetV, w: INDICATOR, h: Math.max(2, r.h - insetV * 2) };
    default: return { x: r.x + inset, y: r.y + r.h - INDICATOR - 1, w: Math.max(2, r.w - inset * 2), h: INDICATOR };
  }
}

/** The Demo's page `t` ms in: the one it started on for a while, then each after it in turn. */
export function tourPage(t, from, count) {
  const n = Math.max(1, Math.round(num(count, 1)));
  const start = ((Math.round(num(from, 0)) % n) + n) % n;
  return (start + Math.floor(Math.max(0, num(t, 0)) / TOUR_MS)) % n;
}

/** Whether the Demo plays: not while a hand is on the container, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
