// scrollPositions.js — where each Scroll Area is scrolled to, for scripts.
//
// A Scroll Area's position while a panel runs is the preview's: it lives in the control's preview
// session, is clamped to what the area holds, and goes out on the scrollX and scrollY ports. The
// model's scrollX and scrollY are only where it starts. So a script that scrolls one must go the
// way the wheel and the thumb go, and the preview surface provides that here, as it provides the
// layout a display shows (stores/displayLayouts.js).
//
// With no preview providing it there is nothing on screen to scroll, and the runtime writes the
// starting position instead.

let provider = null;

/** The preview surface's `{ at(controlId), to(controlId, offset) }`; returns how to withdraw it. */
export function provideScrollPositions(next) {
  provider = next;
  return () => { if (provider === next) provider = null; };
}

/** Whether a preview is holding the positions. */
export function scrollPositionsLive() {
  return provider !== null;
}

/** Where a Scroll Area is now, in pixels, or null when the preview does not have it. */
export function scrollPosition(controlId) {
  const at = provider?.at(String(controlId ?? ''));
  return at ? { x: Number(at.x) || 0, y: Number(at.y) || 0 } : null;
}

/** Scroll one to a point; the preview clamps it and answers where it landed, or null. */
export function scrollTo(controlId, offset) {
  const next = provider?.to(String(controlId ?? ''), offset);
  return next ? { x: Number(next.x) || 0, y: Number(next.y) || 0 } : null;
}
