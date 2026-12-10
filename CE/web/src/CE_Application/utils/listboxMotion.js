/**
 * listboxMotion.js — the Listbox's motion, as numbers: the Components showcase's thirty-eighth part
 * (docs/design/component-presets.md, The Listbox). Pure: the renderer (editor/ListboxRenderer.svelte) asks
 * it how a flash looks some time after a pick, how long a row waits before it arrives, and where a Demo's
 * highlight, pick and scroll are; nothing here is a value sent.
 *
 *   - Select: the picked row flashing as the pick lands; the picked row breathing while it is picked.
 *   - Rows: the rows arriving one after another as the panel opens (cascade).
 *   - The Demo: the highlight walked down the list, a row picked now and then, the list scrolled with it
 *     (browse), or any other row picked now and then (jump), in Preview only, drawn, never sent, never in
 *     an exported plug-in. A pointer over the list takes it over; two seconds after it leaves (or a pick),
 *     it carries on.
 *
 * The Listbox's own hover and selection settings (hoverAnim, selectionAnim, scrollMode, fadeEdges) are its
 * other presets: they play on it already.
 */

export const LISTBOX_DEMOS = Object.freeze(['off', 'browse', 'jump']);
export const LISTBOX_DEMO_LABELS = Object.freeze({ off: 'Off', browse: 'Browse', jump: 'Jump' });

/** How long each thing takes (ms). */
export const FLASH_MS = 560;
export const CASCADE_MS = 260;
export const CASCADE_STAGGER_MS = 45;
/** Past this many rows the rest arrive with the last: a long list does not take a long time. */
export const CASCADE_ROWS = 12;
/** How long after a pointer last left the list (or a pick) before the Demo carries on. */
export const DEMO_RESUME_MS = 2000;
/** Browse moves the highlight once in this long, and picks every PICK_EVERY moves. */
export const BROWSE_STEP_MS = 620;
export const PICK_EVERY = 3;
/** Jump picks once in this long. */
export const JUMP_STEP_MS = 1500;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);

/** The motion settings of a Listbox section that are the showcase's own, each a known word or false. */
export function listboxMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    pickFlash: on('pickFlash'),
    pickPulse: on('pickPulse'),
    cascade: on('cascade'),
    demo: LISTBOX_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const LISTBOX_MOTION_SWITCHES = Object.freeze(['pickFlash', 'pickPulse', 'cascade']);
/** Whether any of it is on: a listbox with none of it draws as it always has. */
export function listboxMoves(motion) {
  return motion.demo !== 'off' || LISTBOX_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- Select and rows ------------------------------------------------------------------------------------

/** A flash `age` ms after a pick landed (0..1). */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** How long row `index` waits before it arrives, as the panel opens. */
export function cascadeDelay(index) {
  return Math.min(CASCADE_ROWS, Math.max(0, Math.floor(num(index, 0)))) * CASCADE_STAGGER_MS;
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A pseudo-random place other than `from` among `count`, the same every time for the same step. */
function otherThan(from, k, count) {
  const h = Math.abs(Math.sin((k + 1) * 78.233) * 43758.5453) % 1;
  const other = Math.floor(h * (count - 1));
  return other >= from ? other + 1 : other;
}

/**
 * The Demo `t` ms in, over the rows that can be picked (`places`, their indices in the list), from
 * `start` (a place): `{ hover, pick }`, each an index in the list, or -1. Browse walks the highlight down
 * a row at a time, round again, and picks where it is every PICK_EVERY moves; Jump picks any other.
 */
export function demoAt(t, places = [], start = 0, demo = 'browse') {
  const n = places.length;
  if (!n) return { hover: -1, pick: -1 };
  const from = Math.min(n - 1, Math.max(0, Math.floor(num(start, 0))));
  const ms = Math.max(0, num(t, 0));
  if (demo === 'jump') {
    const k = Math.floor(ms / JUMP_STEP_MS);
    let at = from;
    for (let j = 0; j < k && n > 1; j += 1) at = otherThan(at, j, n);
    return { hover: places[at], pick: places[at] };
  }
  const k = Math.floor(ms / BROWSE_STEP_MS);
  const hover = (from + k) % n;
  const pick = (from + Math.floor(k / PICK_EVERY) * PICK_EVERY) % n;
  return { hover: places[hover], pick: places[pick] };
}

/** Where the list scrolls to put row `index` in the middle of the view, kept inside what it can scroll. */
export function scrollToShow(index, stride, padTop, rowH, viewH, maxScroll) {
  if (num(index, -1) < 0) return 0;
  const top = num(padTop, 0) + index * num(stride, 0);
  const want = top - (num(viewH, 0) - num(rowH, 0)) / 2;
  return Math.max(0, Math.min(Math.max(0, num(maxScroll, 0)), want));
}

/** Whether the Demo plays: not while a pointer is over the list, nor a while after it left or picked. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
