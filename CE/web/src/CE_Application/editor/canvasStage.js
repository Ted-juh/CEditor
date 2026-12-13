// canvasStage.js — where the editor canvas puts the panel, and how it keeps it there while the
// context bar above the canvas grows and shrinks.
//
// The canvas centres the panel in its height, with at least 40 pixels above it. The context bar
// (layout/ContextBar.svelte) is one row with nothing selected and wraps to two, three or four
// with a control selected, by the control's type and the facet open: measured 33 to 113 pixels in
// a 1366 window, 33 to 87 at 1600, 33 to 61 at 1920. Each pixel it grew came off the canvas, so the
// panel moved down by half of it, or all of it once the panel filled the canvas: selecting a
// control moved the panel under the pointer that had just clicked it, and the next one moved it
// again. A fixed height for the bar would cost up to 113 pixels of a 768-pixel window.
//
// So the canvas is told how far the bar has grown past its one row, and gives that back out of
// the space above the panel: the panel is placed as though the canvas still began where a one-row
// bar ends, and stays where it is on screen. Only when the space above it runs out (a panel that
// fills the canvas, under a bar grown past 32 pixels) does it move, and then by what is short.
//
// A panel that overflows the canvas has nothing above it to give: the canvas scrolls by what is
// short instead (stageShortfall), in the same frame, so it holds still too, wherever it can be
// scrolled. What is left is a panel that just fits, zoomed to fit, under a bar of three rows or
// more: it moves by what neither the space above nor the scroll could take.
//
// The centring is done by the stage's CSS (EditorCanvas.svelte, .canvas-stage), with the
// paddings from stagePadding(), not from a measured height: the measurement arrives a frame after
// the bar has grown, and the panel would jump for that frame. stageTop() is the same placement as
// a number, for the zoom arithmetic in utils/canvasInteractions.js.

/** The context bar's height with one row: 4 + 24 + 4 of padding and row, and its 1-pixel border. */
export const CONTEXT_BAR_REST_HEIGHT = 33;

/** The space the canvas keeps above and beside a panel it cannot centre. */
export const STAGE_MARGIN = 40;

/** The least it leaves above the panel when giving space back to the bar. */
export const STAGE_FLOOR = 8;

/** How far the bar has grown past its one row. */
export function contextBarGrowth(height) {
  const value = Number(height);
  return Number.isFinite(value) ? Math.max(0, value - CONTEXT_BAR_REST_HEIGHT) : 0;
}

function growthOf(growth) {
  const value = Number(growth);
  return Number.isFinite(value) && value > 0 ? value : 0;
}

/**
 * The stage's padding above the panel and the spacer after it. A column flexbox centres the panel
 * between them with auto margins; the spacer shrinks first when there is no room, so a panel
 * taller than the canvas sits `top` from the top with nothing below it, as it always has.
 */
export function stagePadding(growth) {
  const g = growthOf(growth);
  const top = Math.max(STAGE_FLOOR, STAGE_MARGIN - g);
  return { top, tail: top + g };
}

/** Where the stage puts the panel's top in a viewport `viewportHeight` tall: what the CSS does. */
export function stageTop(viewportHeight, panelHeight, growth) {
  const g = growthOf(growth);
  return Math.max(STAGE_FLOOR, Math.max(STAGE_MARGIN, (viewportHeight + g - panelHeight) / 2) - g);
}

/**
 * How far below where it was the stage has had to leave the panel, with the bar `growth` past its
 * one row and a viewport `referenceHeight` tall as it would be with a one-row bar: what the space
 * above the panel could not give back. EditorCanvas scrolls by the change in it when the bar's
 * height changes, so a panel that overflows the canvas stays put as well.
 */
export function stageShortfall(referenceHeight, panelHeight, growth) {
  const g = growthOf(growth);
  const wanted = Math.max(STAGE_MARGIN, (referenceHeight - panelHeight) / 2) - g;
  return Math.max(0, STAGE_FLOOR - wanted);
}
