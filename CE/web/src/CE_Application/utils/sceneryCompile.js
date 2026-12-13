// sceneryCompile.js — a whole layer of background shapes, drawn as one element.
//
// WHAT THIS IS FOR. staticPartBaking folds the unchanging PARTS inside one custom component. This
// folds the unchanging CONTROLS on one layer. On a real panel those are the section boxes, dividers,
// plates and rules that make up the chassis: geometry that is authored once and then never moves,
// but that costs a DOM element each, forever, in every render.
//
// DECLARED, NOT INFERRED, and that is the whole design. The part bake has to work out for itself
// whether something can move, because it runs on every component whether or not anyone asked. Here
// the author says "this layer is scenery" — `kind: 'scenery'` on the layer — and that declaration is
// what makes an aggressive fold safe. It also gives the refusals somewhere to go: a control the
// compiler does not understand stays live and SAYS SO in the dock, rather than silently costing
// performance nobody can account for.
//
// WHEN IT COMPILES. In the editor: when the scenery layer is LOCKED. Lock already means "I am done
// with this, stop me touching it", the dock already has the button, and unlocking decompiles
// instantly — so the compiled and editable states are one click apart and neither is a mode you can
// get stuck in. In preview and export: always, lock or not, because there is nothing to edit there.
// That is the answer to "what happens in preview" that the whole background-designer discussion kept
// running aground on.
//
// TEXT STAYS LIVE. Not a policy choice — see the header of partsToSvg.js. The compiled SVG is drawn
// through an `<img>`, an image document cannot see the page's fonts, and a caption in a stored face
// would silently render in a default one. A control carrying text is refused by name.
//
// DERIVED, NEVER STORED, for the same reasons as the part bake: a document holding both the shapes
// and a picture of the shapes can disagree with itself, needs invalidation, and breaks older builds.
// The cache is keyed by a digest of exactly what was drawn.

import { MOTION_AT_REST } from './motionSources.js';
import { animationsPlay } from './sceneryModel.js';
import { statesChangeSomething } from './quietStates.js';
import { boxElement, svgToDataUrl, whyBackgroundNotDrawable } from './partsToSvg.js';
import { anchoredPositions, fitSettings, fitsAnyAxis, fittedSizeDeep } from './containerFit.js';
import { getChildControls, contentOrigin } from './containment.js';
import { sortControlsForRender } from './controlOrder.js';
import { numberOr } from './primitives.js';
import { SECTION_DEFAULTS } from '../models/sectionDefaults.js';

export const SCENERY_KIND = 'scenery';
export const LAYER_KINDS = ['controls', SCENERY_KIND];

export const isSceneryLayer = (layer) => String(layer?.kind ?? 'controls') === SCENERY_KIND;

/** A scenery layer draws as one image when it is locked; in preview, always. See the header. */
export const sceneryLayerIsCompiled = (layer, { preview = false } = {}) =>
  isSceneryLayer(layer) && (preview || layer?.locked === true);

const num = (value, fallback = 0) => numberOr(value, fallback);

// Sections a scenery control may carry. An allowlist rather than a blocklist: a section added to the
// app next year is refused by default, which is the failure that costs a render and not the one that
// bakes a control whose behaviour nobody here knew about.
//
// Grid is on the list because a container's Grid is snapping, not paint — CanvasControl reads it
// only from the drag path. Effects is on the list but checked, because its DEFAULT is inert and
// refusing every control that merely has the section would refuse the Background type itself.
const SCENERY_SECTIONS = new Set(['Core', 'Transform', 'Background', 'Effects', 'Grid', 'Mouse', 'Children']);
const CHILD_CONTAINER_TYPES = new Set(['Container', 'Group', 'TabContainer', 'ScrollArea']);
/**
 * Motion sections that are nothing at all while their motion is off (the Components showcase's, 2026-12-01):
 * an Image's `Image` and a Group's or a Container's `Frame`. Every Image and every frame carries one, so
 * refusing them by name would have stopped every Image folding into the ground; one with motion on is not
 * drawn here, as it moves.
 */
// The sections and their tests are utils/motionSources.js's (`drawnStill`), where each component's own
// motion is said once.

/**
 * Mouse is drawable only in the exact state that preserves the old container behaviour. Anything
 * authored — including Child Clicks off — needs a live element for its pointer/focus semantics.
 */
function mouseIsSceneryNeutral(control, mouse) {
  const type = String(control?._children?.Core?.controlType ?? '');
  if (!CHILD_CONTAINER_TYPES.has(type) || !mouse || typeof mouse !== 'object') return false;
  const expected = { ...SECTION_DEFAULTS.Mouse, interceptChildClicks: true };
  const keys = Object.keys(mouse);
  return keys.length === Object.keys(expected).length
    && keys.every((key) => Object.hasOwn(expected, key) && Object.is(mouse[key], expected[key]));
}

/**
 * Does this Effects section actually draw anything? Its defaults are all off.
 *
 * The filter test compares each key against ITS OWN default, taken from the model rather than
 * retyped here. The first draft asked `value !== 0 && value !== 100`, on the loose reasoning that
 * filters sit at one or the other when idle. They do not sit at both: blur idles at 0 and saturation
 * at 100, so that test called `saturation: 0` inert (a control drained to greyscale), and
 * `grayscale: 100`, and `invert: 100`, and `brightness: 0` — every one of them a filter at its most
 * extreme, folded into the image with the effect silently dropped.
 *
 * Blend was not consulted at all, so any `mix-blend-mode` other than normal folded the same way.
 */
function effectsAreOn(effects) {
  const children = effects?._children;
  if (!children) return false;
  if (children.Bevel?.enabled === true) return true;
  if ((children.Shadows?.items ?? []).some((item) => item?.enabled === true)) return true;

  const blend = String(children.Blend?.mode ?? 'normal');
  if (blend !== 'normal') return true;

  const defaults = SECTION_DEFAULTS.Effects?._children?.Filters ?? {};
  const filters = children.Filters ?? {};
  return Object.entries(filters).some(([key, value]) => key !== '_type'
    && typeof value === 'number'
    && typeof defaults[key] === 'number'
    && value !== defaults[key]);
}

/**
 * Why this control cannot be folded into the scenery image, or null if it can.
 *
 * Prose, like `whyNotBakeable`, so "why is this layer still 40 elements" has an answer a person can
 * read. Every branch here is a thing the compiler does not draw — none of them is a judgement about
 * whether folding is worth it, which is the caller's business.
 */
export function whyControlNotScenery(control) {
  const children = control?._children;
  if (!children || typeof children !== 'object') return 'not a control';
  if (children.Core?.visible === false) return null;      // nothing to draw: safe to drop

  if (children.Mouse && !mouseIsSceneryNeutral(control, children.Mouse)) {
    return 'has a Mouse section';
  }

  for (const name of Object.keys(children)) {
    // Every type an animation can go on starts with an Animations section (2026-12-02): empty, or
    // holding only animations switched off, it draws nothing and is passed over like Text.
    if (name === 'Animations') {
      if (animationsPlay(control)) return 'it has an animation that plays';
      continue;
    }
    // Every type starts with quiet states too (2026-12-08), which change nothing: passed over the same.
    if (name === 'States') {
      if (statesChangeSomething(children.States)) return 'a state changes how it looks';
      continue;
    }
    if (MOTION_AT_REST[name]) {
      if (!MOTION_AT_REST[name](children[name])) return `its ${name} section moves`;
      continue;
    }
    if (!SCENERY_SECTIONS.has(name)) {
      // Named individually where the name is the interesting part. A Range on the scenery layer is
      // a mistake worth reading; a Turing section is just "not scenery".
      return name === 'Text' ? "carries text (an <img> cannot see the page's fonts)" : `has a ${name} section`;
    }
  }

  if (effectsAreOn(children.Effects)) return 'effects are enabled';

  const transform = children.Transform ?? {};
  if (num(transform.scale, 1) !== 1) return 'transform scale';

  const background = whyBackgroundNotDrawable(children.Background);
  if (background) return background;

  // Fitted size, anchored children and clipping are all HANDLED, not refused — see the drawing
  // section below. The first cut refused a container that sizes itself from its contents on the
  // grounds that measuring it would be a second implementation of CanvasControl's fit. That was
  // the wrong conclusion from a right premise: the fit is not implemented in CanvasControl, it is
  // implemented in containerFit.js, which CanvasControl calls. Calling the same functions is not a
  // second implementation — writing new ones would have been.
  for (const child of getChildControls(control)) {
    const why = whyControlNotScenery(child);
    if (why) return `child "${child?._children?.Core?.name ?? '?'}": ${why}`;
  }

  return null;
}

export const isSceneryControl = (control) => whyControlNotScenery(control) === null;

/* ------------------------------------------------------------------ drawing */

/**
 * One control and its descendants, emitted at an absolute offset in panel space.
 *
 * `position` is the child's already-resolved x/y when its parent anchored it; null means read
 * Transform, which is every top-level control and every child at the default topLeft anchor.
 */
function controlElements(control, offsetX, offsetY, defs, keySeed, position = null) {
  const children = control._children;
  if (children.Core?.visible === false) return '';

  const transform = children.Transform ?? {};
  const x = offsetX + (position ? position.x : num(transform.x));
  const y = offsetY + (position ? position.y : num(transform.y));

  // The SAME size the canvas draws. fittedSizeDeep is what CanvasControl calls; calling it here
  // rather than re-deriving it is the whole reason a fitted container can be compiled at all.
  const size = fitsAnyAxis(control) ? fittedSizeDeep(control) : null;
  const width = size ? size.width : num(transform.width);
  const height = size ? size.height : num(transform.height);

  const self = boxElement({
    x, y, width, height,
    rotation: transform.rotation,
    // Controls rotate about their centre — there is no per-control pivot in the model, and
    // CanvasControl's transform-origin is the default 50% 50%.
    pivotX: 50, pivotY: 50,
    opacity: transform.opacity,
  }, children.Background?._children, defs, keySeed);

  // IN PAINT ORDER, which for nested children is not document order. CanvasControl renders
  // sortControlsForRender(getChildControls(control)) — Core.zIndex, then position. The caller sorts
  // the TOP level and this used to recurse over the raw list, so two overlapping children of a
  // folded container swapped the moment the layer locked.
  const kids = sortControlsForRender(getChildControls(control));
  if (kids.length === 0) return self;

  // A CONTAINER'S ROTATION AND OPACITY BELONG TO ITS WHOLE SUBTREE, and this is the one place that
  // can say so. On the canvas both are CSS properties of the container's element, so every nested
  // child inherits them: `opacity` composites the group as a unit, `transform: rotate()` turns the
  // contents with the box. Emitting the descendants as SIBLING rects — which is what this function
  // does, because SVG has no nesting to inherit through — applies each control's own values and
  // nothing else. A faded group's children stayed fully opaque and a rotated group's children stayed
  // axis-aligned, so locking a scenery layer visibly tore rotated groups apart.
  //
  // One <g> fixes both, and it must wrap only `inner`: `self` already carries its own opacity and
  // its own rotation (boxElement puts both on its rects, or on a group round them), so including it would apply both twice.
  const rotation = num(transform.rotation, 0);
  const groupOpacity = num(transform.opacity, 1);
  let wrap = '';
  if (rotation) {
    const cx = (x + width / 2).toFixed(3);
    const cy = (y + height / 2).toFixed(3);
    wrap += ` transform="rotate(${rotation} ${cx} ${cy})"`;
  }
  if (groupOpacity !== 1) wrap += ` opacity="${groupOpacity.toFixed(3)}"`;

  // Children are positioned inside the parent's CONTENT box, so the padding has to be added before
  // recursing — the same origin containment.contentOrigin hands the canvas. Anchored children are
  // resolved against the content box for the same reason: an anchor is only meaningful once the
  // parent's own size is known, which one line above is where it becomes known.
  const origin = contentOrigin(control);
  const pad = fitSettings(control).padding;
  const anchored = anchoredPositions(kids, width - pad.left - pad.right, height - pad.top - pad.bottom);

  let inner = '';
  kids.forEach((child, index) => {
    inner += controlElements(
      child, x + origin.x, y + origin.y, defs, `${keySeed}_${index}`,
      anchored?.get(child?._children?.Core?.id) ?? null,
    );
  });

  let body = inner;

  if (children.Children?.clip === true) {
    // Clipping. A <clipPath> holding the same rounded rect the box drew, so a child that overhangs
    // is cut exactly where the container's own edge is — including its corner radius, which is why
    // the rect is rebuilt here rather than a plain rectangle being good enough.
    //
    // The rect is NOT rotated, and must not be: a clipPath resolves in the user space of whatever
    // references it, and the reference sits inside the rotation group below. So the unrotated rect
    // is carried round by the same transform its contents are — which is what a rotated clipping
    // container does on the canvas, where the clip is `overflow: hidden` on the rotated element.
    const id = `clip${keySeed}`;
    const radius = Math.min(num(children.Background?._children?.Corners?.radius, 0), Math.min(width, height) / 2);
    defs.push(`<clipPath id="${id}"><rect x="${x}" y="${y}" width="${width}" height="${height}"`
      + (radius > 0 ? ` rx="${radius}" ry="${radius}"` : '') + '/></clipPath>');
    body = `<g clip-path="url(#${id})">${body}</g>`;
  }

  return wrap ? `${self}<g${wrap}>${body}</g>` : self + body;
}

/**
 * Split a layer's controls into the ones that fold and the ones that stay live.
 *
 * Pure. `foldable` keeps the caller's order, which IS paint order — the caller has already sorted.
 */
export function classifySceneryControls(controls) {
  const foldable = [];
  const live = [];
  const refusals = [];

  for (const control of controls ?? []) {
    const why = whyControlNotScenery(control);
    if (why) {
      live.push(control);
      refusals.push({ id: control?._children?.Core?.id ?? null, name: control?._children?.Core?.name ?? '', why });
    } else {
      foldable.push(control);
    }
  }

  return { foldable, live, refusals };
}

/* ------------------------------------------------------------------ the cache */

// One image per distinct drawing, keyed by an exact description of the fields
// that reach the SVG. MIDI bindings and other nonvisual edits reuse the image.
const CACHE_LIMIT = 64;
const byContent = new Map();

function fold(fields, value) {
  fields.push(value);
  return fields;
}

function foldControl(h, control) {
  const children = control._children;
  h = fold(h, children.Core?.visible === false ? 0 : 1);

  const t = children.Transform ?? {};
  for (const key of ['x', 'y', 'width', 'height', 'rotation', 'opacity', 'anchor', 'affectsFit']) h = fold(h, t[key] ?? '');

  const bg = children.Background?._children ?? {};
  const fill = bg.Fill ?? {};
  h = fold(h, fill.colour ?? '');
  h = fold(h, fill.solidEnabled !== false);
  h = fold(h, fill.gradientEnabled === true ? 1 : 0);
  if (fill.gradientEnabled === true && fill.gradient) {
    const g = fill.gradient;
    for (const key of ['type', 'angle', 'centerX', 'centerY', 'radiusX', 'radiusY']) h = fold(h, g[key] ?? '');
    for (const stop of g.stops ?? []) h = fold(fold(h, stop.color ?? ''), stop.position ?? '');
  }
  const border = bg.Border ?? {};
  h = fold(fold(fold(h, border.enabled === true ? 1 : 0), border.thickness ?? 0), border.colour ?? '');
  h = fold(h, bg.Corners?.radius ?? 0);

  // The Children section is folded whether or not there ARE children, because the emitter measures
  // every control the same way: fitsAnyAxis / fittedSizeDeep run before the child list is even
  // looked at, so an EMPTY fitted container's drawn size comes from minWidth/minHeight and its
  // padding alone. Guarding this block on `kids.length` meant editing any of those on an empty
  // section returned the cached image unchanged — the box stayed its old size until something
  // unrelated on the layer happened to move.
  const c = children.Children ?? {};
  if (children.Children) {
    for (const key of [
      'padding', 'paddingLeft', 'paddingRight', 'paddingTop', 'paddingBottom',
      'fitWidth', 'fitHeight', 'minWidth', 'minHeight', 'clip',
    ]) h = fold(h, c[key] ?? '');
  }
  for (const child of sortControlsForRender(getChildControls(control))) h = foldControl(h, child);
  return fold(h, ']');
}

function digestOf(controls, width, height) {
  let h = fold(fold([], width), height);
  for (const control of controls) h = foldControl(h, control);
  return JSON.stringify(h);
}

export const sceneryCacheSize = () => byContent.size;
export const clearSceneryCache = () => byContent.clear();

/**
 * The render-time entry point: a layer's controls in, one data URL plus the ones left live, out.
 *
 * Returns `url: null` whenever there is nothing to fold, so a caller can render the layer normally
 * on a falsy check and never needs to know the rules.
 */
export function compileScenery(controls, width, height) {
  const { foldable, live, refusals } = classifySceneryControls(controls);
  if (foldable.length === 0 || !(width > 0 && height > 0)) {
    return { url: null, folded: 0, live: controls ?? [], refusals };
  }

  const key = `${digestOf(foldable, width, height)}`;
  let url = byContent.get(key);
  if (url === undefined) {
    const defs = [];
    const body = foldable.map((control, index) => controlElements(control, 0, 0, defs, index)).join('');
    url = body
      ? svgToDataUrl(`<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}" viewBox="0 0 ${width} ${height}">`
        + (defs.length ? `<defs>${defs.join('')}</defs>` : '')
        + `${body}</svg>`)
      : null;
    if (byContent.size >= CACHE_LIMIT) byContent.delete(byContent.keys().next().value);
    byContent.set(key, url);
  }

  if (!url) return { url: null, folded: 0, live: controls ?? [], refusals };
  return { url, folded: foldable.length, live, refusals };
}
