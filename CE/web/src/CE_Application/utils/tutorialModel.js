/**
 * A tutorial: steps a person does in the real editor, with a layer over it that points at the next
 * thing to click. Nothing here touches the page; the layer (layout/TutorialOverlay.svelte) and the
 * store (stores/tutorial.js) hand it what it needs.
 *
 * A step is
 *   { id, title, text, hints, done(ctx), manual?, free? }
 * - `hints`, in order of preference: { target, when?, text, area?, side? }; `text` may be a function of
 *   the context, and `side` ('below', 'above', 'left', 'right') is where the bubble goes if it fits. The first whose `when` passes and whose
 *   target is on screen is the one pointed at. A step that takes several clicks lists its later
 *   clicks first ("Create Panel" in the dialog, else "New Panel" in the open menu, else the File
 *   menu), so the pointer follows the person without the step having to track where they are.
 *   `target` is a CSS selector, or a function of the context giving one. A hint with no target is a
 *   sentence with nothing to point at. `area`, a selector too, is what is left lit and clickable
 *   round the target where that is more than the target itself (the whole New Panel dialog, with
 *   the ring on its Create button).
 * - `done(ctx)`: true once the person has done what the step asks. A step moves on by itself then.
 * - `manual`: the step moves on with a button of that name instead ('Next', 'Finish').
 * - `free`: clicks are not held to the target (a step that edits fields and opens pickers).
 */

/** The hint to show: the first that applies and whose target is on screen. */
export function currentHint(step, ctx) {
  for (const hint of step?.hints ?? []) {
    if (hint.when && !safe(() => hint.when(ctx))) continue;
    const selector = typeof hint.target === 'function' ? safe(() => hint.target(ctx)) : hint.target;
    // A hint's words may say what is on screen now (the tool just opened), so they can be a function too.
    const text = typeof hint.text === 'function' ? safe(() => hint.text(ctx)) ?? '' : hint.text;
    if (!selector) {
      if (hint.target === undefined) return { ...hint, text, selector: null, element: null, areaElement: null };
      continue;
    }
    const element = ctx?.find?.(selector) ?? null;
    if (element) return { ...hint, text, selector, element, areaElement: (hint.area && ctx.find(hint.area)) || element };
  }
  return null;
}

/** Whether a step is done: its own test, never an error. */
export function stepDone(step, ctx) {
  if (!step?.done) return false;
  return safe(() => step.done(ctx)) === true;
}

function safe(fn) {
  try { return fn(); } catch { return undefined; }
}

/**
 * Where the bubble goes beside a target: to its right, else left, else below, else above, whichever
 * fits inside the window first; with no target, in the middle. `target` and the result are in
 * window pixels. `zone`, the panel the target is in (Properties, the dock), is what the bubble goes
 * beside when it is beside the target, so it never lies over the fields next to it.
 */
export function placeBubble(target, bubble, viewport, gap = 16, margin = 8, zone = null, prefer = '') {
  const { width: bw, height: bh } = bubble;
  const { width: vw, height: vh } = viewport;
  const clampX = (x) => Math.max(margin, Math.min(vw - bw - margin, x));
  const clampY = (y) => Math.max(margin, Math.min(vh - bh - margin, y));
  if (!target) return { x: clampX((vw - bw) / 2), y: clampY((vh - bh) / 2), side: 'centre' };
  const midY = target.y + target.height / 2 - bh / 2;
  const midX = target.x + target.width / 2 - bw / 2;
  const right = Math.max(target.x + target.width, zone ? zone.x + zone.width : -Infinity);
  const left = Math.min(target.x, zone ? zone.x : Infinity);
  const sides = [
    { side: 'right', x: right + gap, y: midY, fits: right + gap + bw <= vw - margin },
    { side: 'left', x: left - gap - bw, y: midY, fits: left - gap - bw >= margin },
    { side: 'below', x: midX, y: target.y + target.height + gap, fits: target.y + target.height + gap + bh <= vh - margin },
    { side: 'above', x: midX, y: target.y - gap - bh, fits: target.y - gap - bh >= margin },
  ];
  // A hint may ask for a side, where the bubble would cover what sits next to its target.
  const pick = sides.find((s) => s.side === prefer && s.fits) ?? sides.find((s) => s.fits) ?? sides[2];
  return { x: clampX(pick.x), y: clampY(pick.y), side: pick.side };
}

/** The cut-out round a target: its box and a little room. */
export function padRect(rect, pad = 6) {
  if (!rect) return null;
  return { x: rect.x - pad, y: rect.y - pad, width: rect.width + 2 * pad, height: rect.height + 2 * pad };
}

/** Whether a click at a point lands in one of the rects. */
export function insideAny(point, rects) {
  return (rects ?? []).some((r) => r && point.x >= r.x && point.x <= r.x + r.width && point.y >= r.y && point.y <= r.y + r.height);
}

/** "Step 3 of 10". */
export function stepCount(index, steps) {
  return `Step ${index + 1} of ${steps.length}`;
}
