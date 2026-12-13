/**
 * measuringContext.js — a canvas context to measure text in, one per font, kept.
 *
 * Setting a context's `font` brings the document's style up to date first: WebKit does it in
 * CanvasRenderingContext2D::setFont, to resolve sizes like `larger` against the canvas, and returns
 * early only when the same font is set again on the same context. Text was laid out on a fresh canvas
 * each time, so every layout set a font on a new context, and in the middle of a frame whose style
 * was not yet worked out that meant working out the whole page's style there and then. Turning the
 * Reactor's core in WebKitGTK laid out four controls' text a move: 53 font sets in twelve moves took
 * 680 ms, 13 ms each, a quarter of the move (docs/design/animation-performance.md, item 1). In a
 * benchmark, with the style up to date, the same set cost nothing, which is why it was not found.
 *
 * A context made here keeps the font it was given, so it is set once. It follows a web font as it
 * loads, as any context does (its font listens to the document's fonts). `null` where there is no
 * document, or no 2D context, as a fresh canvas would have given.
 */

const contexts = new Map();
// Fonts a page measures in are few; this many is only a bound, so a script naming a new size every
// frame cannot grow it without end.
const MOST = 64;

/** A context whose font is `font` (a CSS font shorthand), to measure in and nothing else. */
export function measuringContext(font) {
  if (typeof document === 'undefined' || typeof document.createElement !== 'function') return null;
  const key = String(font ?? '');
  if (contexts.has(key)) return contexts.get(key);
  let context = null;
  try {
    context = document.createElement('canvas').getContext?.('2d') ?? null;
    if (context && key) context.font = key;
  } catch {
    context = null;
  }
  if (contexts.size >= MOST) contexts.delete(contexts.keys().next().value);
  contexts.set(key, context);
  return context;
}
