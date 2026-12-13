/**
 * renderEngine.js — what the engine drawing the page does with something that moves.
 *
 * Off Windows the app and its plug-ins draw with WebKitGTK, and WebKitGTK as they run it does not
 * composite: whatever changes is painted again, and with it everything that overlaps it (CLAUDE.md,
 * "WebKitGTK draws SVG differently"). Chromium, which Windows draws with, moves a layer without
 * painting anything. So work that costs nothing in one can cost a frame in the other, and the few
 * places that draw differently for it ask here.
 */

/** Whether every frame of a move repaints what it moves and what lies over it: WebKitGTK. */
export function repaintsWhatMoves(userAgent = typeof navigator !== 'undefined' ? navigator.userAgent : '') {
  const ua = String(userAgent ?? '');
  return /AppleWebKit/.test(ua) && !/Chrome|Chromium|Edg\//.test(ua) && /Linux|X11/.test(ua) && !/Android/.test(ua);
}

/** Device pixels a CSS pixel, or 1 where there is no window. */
export function devicePixelRatioNow() {
  const ratio = typeof window !== 'undefined' ? Number(window.devicePixelRatio) : 1;
  return ratio > 0 ? ratio : 1;
}
