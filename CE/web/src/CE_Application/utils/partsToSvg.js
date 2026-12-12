// partsToSvg.js — turn a custom component's UNCHANGING parts into one SVG.
//
// WHY. A GAIA fader is 26 parts and 22 of them are printed scale marks that never move. A knob is
// 16 parts and only the pointer turns. Across that panel: 3,295 parts, 2,821 of which nothing can
// ever change. Every one is a DOM element the browser creates, styles, lays out and paints, and
// 12,025 of them is most of what "opening this panel is slow" is made of.
//
// So the ones that cannot change are compiled to a single SVG and drawn as one element. Measured on
// the GAIA panel: 12,025 surface nodes -> 5,509, load script 2,295 ms -> 1,280 ms, heap 333 MB ->
// 182 MB. SVG rather than a bitmap because it is one element EITHER way and the SVG stays sharp at
// any zoom — the resolution objection to baking simply does not apply.
//
// WHAT THIS FILE IS NOT. It is not a general SVG exporter, and it must never try to be. The parts
// model has blend modes, filters, image fills, chamfered corners, dashed borders, arc meta, percent
// units and text — and the rule here is that anything this file does not understand COMPLETELY is
// refused, by name, so the caller leaves it as a live part. A part that bakes wrong looks exactly
// like a design change nobody made, and it looks that way silently. Refusing is cheap; being wrong
// is not. `whyNotBakeable` returns the reason as a string precisely so that refusing is the easy
// path and widening the subset is a deliberate act with a test attached.
//
// TEXT IS REFUSED, and the reason is not the one this comment used to give. The old wording said
// SVG and CSS text metrics differ, which is true and would only ever cost a pixel — it reads like a
// preference, and it is why "surely a declared conversion could allow text" kept coming up. The
// real constraint is harder: the compiled SVG is drawn through an `<img>`, and an image document is
// isolated. It cannot see the page's fonts — not the faces the app registered for imported fonts
// (Settings, or those a panel carries: utils/documentFonts.js), and not reliably the system ones either. A caption in a custom face therefore
// renders in a default face, silently, and looks like the font failed to load rather than like the
// bake did something. Nothing about declaring the intent up front changes that; embedding the face
// in every image would, and costs more than the DOM node it saves. This applies to the scenery
// compile in sceneryCompile.js for exactly the same reason, and it is why a control carrying text
// stays live there too.

// WHAT IS DRAWN (widened 2026-12-12, each shape read off the branch of InteractivePartRenderer
// that draws it live, and held to it in pixels by browser-checks/partBake.mjs):
//
//   a box                       rectangle, roundedRectangle: Fill, Border, Corners, as before
//   a round shape               circle, ring, capsule: the box at its roundest, the gradient inside
//                               the border where the live one's layer is
//   a polygon, a closed Pen     the eleven of shapeGeometry.js and `meta.vectorPoints`
//   a line, an open Pen path    a stroke, with the live renderer's fallbacks for colour and width
//   a compound path             `meta.pathData`: what the SVG, PDF and Illustrator importers make of
//                               every shape, and what Smooth and Flatten make of a Pen path. Closed
//                               and without a border, a fill; open, a stroke.
//
// Before this, a component imported from a drawing baked nothing at all: every one of its layers is
// a path. What is still refused, and why, is each a line in whyNotBakeable.

import { numberOr } from './primitives.js';
import { normalizeCorner } from './cornerNormalization.js';
import { partShape } from './partShape.js';
import { polygonToSvgPoints } from './shapeGeometry.js';
import { scalePathData } from './svgPathScale.js';
import { hasBackgroundEffects } from './surfaceEffects.js';

/** `FFB9C4CD` (AARRGGBB) -> `{ hex: '#B9C4CD', alpha: 1 }`. */
function argb(raw, fallbackHex = '#000000') {
  const text = String(raw ?? '').replace('#', '').trim();
  if (!/^[0-9a-fA-F]{6,8}$/.test(text)) return { hex: fallbackHex, alpha: 1 };
  const hex = text.length === 6 ? `FF${text}` : text;
  return { hex: `#${hex.slice(2)}`, alpha: parseInt(hex.slice(0, 2), 16) / 255 };
}

const num = (value, fallback = 0) => numberOr(value, fallback);

/** Fields that must be at their default for a part to be understood by this file. */
function layoutIsPlain(layout) {
  if (!layout) return 'no layout';
  if (String(layout.mode ?? 'absolute') !== 'absolute') return `layout mode "${layout.mode}"`;
  for (const unit of ['xUnit', 'yUnit', 'widthUnit', 'heightUnit']) {
    if (String(layout[unit] ?? 'px') !== 'px') return `${unit} is "${layout[unit]}"`;
  }
  if (String(layout.anchorX ?? 'left') !== 'left' || String(layout.anchorY ?? 'top') !== 'top') return 'non top-left anchor';
  if (num(layout.scale, 1) !== 1) return 'layout scale';
  if (num(layout.offsetX, 0) !== 0 || num(layout.offsetY, 0) !== 0) return 'layout offset';
  return null;
}

/**
 * Is the solid fill layer painting?
 *
 * BackgroundRenderer's own rule (CE_Panel/components/BackgroundRenderer.svelte), which is a
 * tri-state and not a boolean: an explicit `solidEnabled` wins, and only when it is ABSENT does the
 * legacy `Background.mode` decide. `mode` lives on the section rather than in its `_children`, so
 * callers that have only the children pass nothing and get the modern reading — which is why
 * fillIsPlain refuses the legacy case outright rather than guessing at it.
 */
export const solidFillIsOn = (fill, mode) => (fill?.solidEnabled !== undefined
  ? fill.solidEnabled !== false
  : (mode === 'none' ? 'overlay' : (mode || 'solid')) === 'solid');

function fillIsPlain(fill, mode) {
  if (!fill) return null;
  if (fill.imageEnabled === true || fill.overlayEnabled === true) return 'image or overlay fill';
  if (fill.soloLayer) return 'solo fill layer';
  // A frame with nothing inside it — border on, solid layer off — is a normal thing to draw, and
  // boxElement now omits the fill rect for it. What cannot be read from the children alone is the
  // LEGACY spelling, where `solidEnabled` is absent and `Background.mode` decides; a caller that
  // knows the mode passes it, and one that does not gets a refusal rather than an opaque rectangle
  // painted over a control that renders transparent.
  if (fill.solidEnabled === undefined && mode !== undefined && !solidFillIsOn(fill, mode)) {
    return `legacy fill mode "${mode}"`;
  }
  for (const layer of ['solid', 'gradient', 'image', 'overlay']) {
    if (fill[`${layer}Muted`] === true) return `muted ${layer} layer`;
    const blend = String(fill[`${layer}Blend`] ?? 'normal');
    if (blend !== 'normal') return `${layer} blend mode "${blend}"`;
  }
  // The order the layers are painted in is the author's (`layerOrder`), and a layer left off the
  // list is not painted at all. The emitters below paint solid, then gradient.
  if (Array.isArray(fill.layerOrder) && fill.layerOrder.length) {
    const solidAt = fill.layerOrder.indexOf('solid');
    const gradientAt = fill.layerOrder.indexOf('gradient');
    const solidOn = fill.solidEnabled !== false;
    const gradientOn = fill.gradientEnabled === true;
    if ((solidOn && solidAt < 0) || (gradientOn && gradientAt < 0) || (solidOn && gradientOn && gradientAt < solidAt)) {
      return 'fill layer order';
    }
  }
  // A layer that paints clipped to the inside of the border, or not clipped to the shape at all.
  for (const layer of ['solid', 'gradient']) {
    const on = layer === 'solid' ? fill.solidEnabled !== false : fill.gradientEnabled === true;
    const clip = String(fill[`${layer}ClipMode`] ?? 'shape');
    if (on && clip !== 'shape') return `${layer} clip mode "${clip}"`;
  }
  if (fill.gradientEnabled === true) return gradientIsPlain(fill);
  return null;
}

/**
 * Why this gradient cannot be drawn as the CSS one is, or null.
 *
 * gradientElement draws a linear gradient at any angle and a radial one of any ellipse, in the
 * pixels of the box, as CSS lays them out. What it cannot say:
 *   `edge` — gradientCSS.buildStops splits every stop into a flat band, so an edged gradient is
 *     hard colour steps live and a smooth ramp compiled.
 *   a translucent stop — CSS blends stops with their alpha multiplied in, SVG without, so a fade to
 *     transparent passes through different colours on the way.
 *   a stop outside 0..100 — CSS extends the ramp past the box; SVG clamps the offset.
 *   fewer than two stops — the live renderers draw a flat #333333, or nothing, depending on which
 *     one it is.
 */
function gradientIsPlain(fill) {
  const gradient = fill.gradient ?? {};
  const type = String(gradient.type ?? '');
  if (type !== 'linear' && type !== 'radial') return `gradient type "${type}"`;
  if (num(fill.gradientOpacity, 100) !== 100) return 'gradient opacity';
  if (num(gradient.edge, 0) !== 0) return 'gradient edge hardness';
  const stops = Array.isArray(gradient.stops) ? gradient.stops : [];
  if (stops.length < 2) return 'gradient with fewer than two stops';
  for (const stop of stops) {
    const position = Number(stop?.position);
    if (!Number.isFinite(position) || position < 0 || position > 100) return 'gradient stop outside 0 to 100';
    const hex = String(stop?.color ?? '').replace(/^#/, '');
    if (/^[0-9a-f]{8}$/i.test(hex) && hex.slice(0, 2).toUpperCase() !== 'FF') return 'translucent gradient stop';
  }
  if (type === 'radial' && !(num(gradient.radiusX, 50) > 0 && num(gradient.radiusY, 50) > 0)) return 'radial gradient with no radius';
  return null;
}

function borderIsPlain(border) {
  if (!border || border.enabled !== true) return null;
  if (border.linked === false) return 'per-side border';
  if (String(border.style ?? 'solid') !== 'solid') return `border style "${border.style}"`;
  if (border.fillGradient || border.fillImage || border.fillOverlay) return 'decorated border fill';
  return null;
}

function cornersArePlain(corners, border) {
  if (!corners) return null;

  // A corner whose border is switched off is a GAP in the outline: borderSegments.js draws four
  // detached sides and simply omits that corner's arc, so the live control has a hole where this
  // emitter would put a continuous stroked rect. Checked before the radius short-circuit and
  // independently of it, because isCornerOn() does not consult the radius either — and only when a
  // border is actually being drawn, since with no border there is no outline to break.
  if (border?.enabled === true) {
    const off = ['tl', 'tr', 'br', 'bl'].filter((pos) => normalizeCorner(corners, pos).borderEnabled === false);
    if (off.length) return `corner border off (${off.join(', ')})`;
  }

  if (num(corners.radius, 0) === 0) return null;            // square: nothing to disagree about
  if (corners.linked === false) return 'per-corner radii';
  if (String(corners.style ?? 'rounded') !== 'rounded') return `corner style "${corners.style}"`;
  if (String(corners.direction ?? 'outward') !== 'outward') return 'inward corners';
  return null;
}

/** The kinds the box branch of the live renderer draws: Fill, Border and Corners on a rectangle. */
const BOX_KINDS = new Set(['rectangle', 'roundedrectangle']);

/**
 * Which emitter draws this part: 'box', 'round', 'polygon', 'openPolygon', 'line', 'outline',
 * 'openPath', or null for a part none of them draws. Read off partShape, as the live renderer is,
 * so the two cannot disagree about what a kind is.
 */
function emitterFor(part) {
  const shape = partShape(part);
  if (shape.rendersBooleanGroup || shape.rendersValueArc || shape.rendersArcTrack
    || shape.rendersEnvelopePath || shape.rendersWaveformIcon) return null;
  if (shape.rendersLine) return 'line';
  if (shape.compoundPathData) return shape.rendersOutline ? 'outline' : 'openPath';
  if (shape.polygonVerts) return shape.rendersOpenPath ? 'openPolygon' : 'polygon';
  if (shape.usesSimpleBackground) return 'round';
  return BOX_KINDS.has(String(part?.kind ?? 'rectangle').toLowerCase()) ? 'box' : null;
}

/** A border that draws: on, and with a thickness. The live vector and round branches' own test. */
const borderDraws = (border) => border?.enabled === true && num(border?.thickness, 0) > 0;

/**
 * Why this part cannot be baked, or null if it can.
 *
 * Returned as prose rather than a boolean so a refusal can be logged, counted and read — the
 * question "why is this panel not getting faster" has to have an answer.
 */
export function whyNotBakeable(part) {
  if (!part || typeof part !== 'object') return 'not a part';
  if (part.visible === false) return null;                   // invisible: nothing to draw, safe to drop
  // A rendered look (utils/layerRenderedLook.js) is an image made live from the set's lamp.
  if (String(part.look ?? '') === 'rendered') return 'a rendered look';
  const kind = String(part.kind ?? 'rectangle').toLowerCase();
  const meta = part.meta ?? {};
  // What the renderer draws by `meta.renderer` whatever the kind says (partShape.drawnAs).
  if (String(meta.renderer ?? '').trim()) return `renderer "${meta.renderer}"`;
  const emitter = emitterFor(part);
  if (!emitter) {
    // A path with neither points nor path data is drawn as a box by the live renderer, which is
    // nobody's intent; left live rather than agreed with.
    return kind === 'path' ? 'a path with no points' : `part kind "${kind}"`;
  }

  const children = part._children ?? {};
  if (children.Text) return 'text part (an <img> cannot see the page\'s fonts)';
  if (children.Effects) return 'effects section';
  if (meta.valueArc || meta.arcTrack || meta.ringArc) return 'arc meta';
  if (part.clipChildren === true) return 'clips children';
  // A mask is the layer's own (utils/partMask.js): drawn live, never folded into the picture.
  if (part.mask?.src && part.mask.enabled !== false) return 'a mask';
  // Each of these is something the live renderer draws ON a part that the emitters below do not,
  // so a part carrying one used to bake to its bare box, the icon or the picture gone.
  if (children.Icon && String(children.Icon.source ?? 'none') !== 'none') return 'an icon';
  if (children.Image?.source) return 'a picture';
  if (meta.sliderControl) return 'a knob or slider carried as a part';
  if (meta.surfaceEffects === true) return 'casts a control\'s shadows';
  // An operand of a combined shape is not drawn as itself: the group draws what they combine to.
  if (meta.booleanGroup) return 'an operand of a combined shape';

  const layout = layoutIsPlain(children.Layout);
  if (layout) return layout;
  const turned = Math.abs(num(children.Layout.rotation, 0)) > 0.001;
  // Turned, an orbiting layer goes round its pivot and stays upright; the emitters turn in place.
  if (turned && meta.orbit === true) return 'orbits its pivot';
  // Turned, a fixed-light outline turns under a fill that stays upright.
  if (turned && meta.fixedLight === true && emitter === 'outline') return 'a fixed light on a turned outline';

  const section = children.Background;
  const background = section?._children;
  if (!background) return 'no background to draw';
  if (hasBackgroundEffects(section)) return 'background effects';
  const fill = fillIsPlain(background.Fill, section.mode);
  if (fill) return fill;

  if (emitter === 'outline') {
    // A border along an outline is bands measured inward from it (utils/outlineBorder.js), each an
    // inset Paper.js works out and hands back later. Nothing here can draw that.
    return background.Border?.enabled === true ? 'border along an outline' : null;
  }
  const border = borderIsPlain(background.Border);
  if (border) return border;
  if (emitter === 'box') return cornersArePlain(background.Corners, background.Border);
  if (emitter === 'round' && borderDraws(background.Border)) {
    // CSS lets a border grow until it is the whole shape; a stroke that wide spills out of it.
    const least = Math.min(num(children.Layout.width), num(children.Layout.height));
    if (num(background.Border.thickness, 0) * 2 > least) return 'border thicker than the shape';
  }
  return null;
}

export const isBakeable = (part) => whyNotBakeable(part) === null;

/**
 * Why this Background cannot be drawn, or null.
 *
 * The same checks `whyNotBakeable` runs on a box, exported so the scenery compile refuses EXACTLY
 * what the part bake refuses. Controls and parts carry the identical Fill/Border/Corners sections,
 * and two lists of "things we understand" that were meant to agree would not stay agreeing.
 */
export function whyBackgroundNotDrawable(background) {
  const children = background?._children;
  if (!children) return 'no background to draw';
  if (hasBackgroundEffects(background)) return 'background effects';
  return fillIsPlain(children.Fill, background.mode)
    ?? borderIsPlain(children.Border)
    ?? cornersArePlain(children.Corners, children.Border);
}

const escapeText = (value) => String(value).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
const fixed = (value) => Number(value).toFixed(3).replace(/^-(0\.0+)$/, '$1');   // never "-0.000"

/** A stop's colour as gradientCSS.gradientStopCSS reads it: RRGGBB, or the panel's AARRGGBB. */
function stopElement(stop) {
  const hex = String(stop?.color ?? '000000').replace(/^#/, '');
  const eight = /^[0-9a-f]{8}$/i.test(hex);
  const alpha = eight ? parseInt(hex.slice(0, 2), 16) / 255 : 1;
  return `<stop offset="${num(stop?.position, 0)}%" stop-color="#${escapeText(eight ? hex.slice(2) : hex)}"`
    + `${alpha < 1 ? ` stop-opacity="${fixed(alpha)}"` : ''}/>`;
}

/**
 * A gradient as CSS lays it out over `box`, in the box's own pixels (`userSpaceOnUse`).
 *
 * NOT IN PERCENT OF THE SHAPE, which is what this used to emit and is only right at 0, 90, 180 and
 * 270 degrees. CSS runs a linear gradient along a line through the box's centre at the angle, as
 * long as it takes to put the 0% and 100% colours exactly in the corners:
 * |w·sin a| + |h·cos a|. A unit vector in percent of the bounding box is a different line: at 45°
 * on a square it stops short of the corners, and on any other box it is not at 45° at all. Every
 * gradient in the four panels in the repository is at 90 or 180, which is how it went unseen.
 *
 * A box rather than the shape's own bounds for a second reason: a polygon's and a path's gradient
 * is painted live on the PART's box and clipped to the shape, so it starts where the box starts.
 *
 * A radial one is CSS's `ellipse rx% ry% at cx% cy%`: radii in percent of the box's width and
 * height, so an ellipse on any box that is not square, drawn as a unit circle scaled to it.
 */
function gradientElement(gradient, id, box) {
  const stops = (gradient.stops ?? [])
    .map((stop, index) => ({ stop, index }))
    .sort((a, b) => num(a.stop?.position, 0) - num(b.stop?.position, 0) || a.index - b.index)   // CSS sorts them too
    .map(({ stop }) => stopElement(stop))
    .join('');

  if (String(gradient.type) === 'radial') {
    const cx = box.x + (box.width * num(gradient.centerX, 50)) / 100;
    const cy = box.y + (box.height * num(gradient.centerY, 50)) / 100;
    const rx = (box.width * num(gradient.radiusX, 50)) / 100;
    const ry = (box.height * num(gradient.radiusY, 50)) / 100;
    return `<radialGradient id="${id}" gradientUnits="userSpaceOnUse" cx="0" cy="0" r="1"`
      + ` gradientTransform="translate(${fixed(cx)} ${fixed(cy)}) scale(${fixed(rx)} ${fixed(ry)})">${stops}</radialGradient>`;
  }
  // CSS gradient angles: 0deg points up, 90deg points right (gradientCSS's default when unset).
  const radians = num(gradient.angle, 90) * (Math.PI / 180);
  const dx = Math.sin(radians);
  const dy = -Math.cos(radians);
  const half = (Math.abs(box.width * dx) + Math.abs(box.height * dy)) / 2;
  const cx = box.x + box.width / 2;
  const cy = box.y + box.height / 2;
  return `<linearGradient id="${id}" gradientUnits="userSpaceOnUse" x1="${fixed(cx - dx * half)}" y1="${fixed(cy - dy * half)}"`
    + ` x2="${fixed(cx + dx * half)}" y2="${fixed(cy + dy * half)}">${stops}</linearGradient>`;
}

/**
 * The fill layers that paint, bottom first, as `fill` attributes: the solid colour, then the
 * gradient over it. BOTH when both are on, as the live renderer draws two layers: under an opaque
 * gradient the solid shows only in the antialiased edge, and that edge is part of the picture.
 *
 * A solid layer with no colour paints nothing (BackgroundRenderer gates on `fill.colour`), where
 * this file used to paint it black. The legacy `Background.mode` spelling of "off" is refused
 * upstream by fillIsPlain, which is the only reading that needs the section.
 */
function fillPaints(fill, defs, key, gradientBox) {
  const paints = [];
  if (fill?.solidEnabled !== false && fill?.colour) {
    const colour = argb(fill.colour, '#000000');
    paints.push(` fill="${colour.hex}" fill-opacity="${fixed(colour.alpha)}"`);
  }
  if (fill?.gradientEnabled === true && fill.gradient) {
    const id = `g${key}`;
    defs.push(gradientElement(fill.gradient, id, gradientBox));
    paints.push(` fill="url(#${id})"`);
  }
  return paints;
}

/**
 * One filled, optionally bordered, optionally rotated box -> its `<rect>`s.
 *
 * Shared by the part bake and the scenery compile (utils/sceneryCompile.js), deliberately: two
 * emitters for the same Fill/Border/Corners sections would drift, and the whole safety argument for
 * baking rests on the compiled picture being indistinguishable from the live one.
 *
 * THE BORDER IS ITS OWN RECT, INSET BY HALF ITS THICKNESS, which is not a detail. The live renderer
 * draws a border as SVG segments starting at `thickness / 2` from the edge (borderSegments.js), so
 * the stroke lies ENTIRELY INSIDE the box, over a fill that occupies the whole box. A single rect
 * carrying both fill and stroke cannot say that: the stroke would straddle the outline and put half
 * a border outside the element on every side, so a bordered box baked a pixel larger than it
 * rendered. Two rects — full-box fill, inset stroke — is what the renderer actually does.
 *
 * OPACITY AND ROTATION go on a `<g>` round the rects when there is more than one of them, and on
 * the rect itself when it is alone. They used to be multiplied into each rect's own fill and
 * stroke, which is a different picture wherever two of them overlap: a translucent part's border
 * let its fill show through, where CSS fades the part as one picture.
 *
 * @param geometry {{x, y, width, height, rotation, pivotX, pivotY, opacity}}
 * @param background the Background section's `_children` — { Fill, Border, Corners }
 * @param options `round`: every corner at its roundest and the gradient inside the border, the way
 *                the live renderer draws a circle, a ring and a capsule
 */
export function boxElement(geometry, background, defs, key, { round = false } = {}) {
  const width = num(geometry.width);
  const height = num(geometry.height);
  if (!(width > 0 && height > 0)) return '';

  const x = num(geometry.x);
  const y = num(geometry.y);
  const fill = background?.Fill ?? {};
  const border = background?.Border ?? {};
  const least = Math.min(width, height);
  const radius = round ? least / 2 : Math.min(num(background?.Corners?.radius, 0), least / 2);
  const thickness = border.enabled === true ? Math.max(0, num(border.thickness, 0)) : 0;
  const rounded = (r) => (r > 0 ? ` rx="${r}" ry="${r}"` : '');
  const rect = (bx, by, bw, bh, r, paint) => `<rect x="${bx}" y="${by}" width="${bw}" height="${bh}"${rounded(r)}${paint}/>`;

  // A round shape's gradient is a layer INSIDE its border (`inset: 0` of a bordered box is its
  // padding box), rounded to that smaller box; a box's lies under the border, on the whole of it.
  const inner = round && thickness > 0
    ? { x: x + thickness, y: y + thickness, width: Math.max(0, width - thickness * 2), height: Math.max(0, height - thickness * 2) }
    : { x, y, width, height };
  // Never let the inset invert the box: a 2px border on a 3px divider would otherwise emit a
  // negative width, which is an invalid rect the renderer drops in silence.
  const inset = Math.min(thickness / 2, least / 2);
  const borderColour = argb(border.colour, '#FFFFFF');
  let stroke = '';
  if (thickness > 0) {
    // The radius is authored against the OUTER edge; the stroke's centreline sits `inset` inside it,
    // so its radius shrinks by the same amount — exactly how a CSS border-radius narrows inward.
    const strokeRadius = Math.max(0, Math.min(radius - inset, least / 2 - inset));
    stroke = rect(x + inset, y + inset, width - inset * 2, height - inset * 2, strokeRadius,
      ` fill="none" stroke="${borderColour.hex}" stroke-opacity="${fixed(borderColour.alpha)}" stroke-width="${thickness}"`);
  }

  // A ROUND SHAPE IS ONE ELEMENT LIVE, a div with a background and a border, and a browser does not
  // let that background show at the border's outer edge: under an opaque border it paints the
  // background short of it. Filling the whole shape and stroking over it left a rim of the fill's
  // colour in the antialiased edge, 14 pixels of it on a 44px circle at 2x. So under an opaque
  // border the fill stops at the stroke's centreline, where the stroke covers its edge either way.
  // (A box is two elements live, fill and border, and bleeds the same in both: it keeps the whole.)
  const solidBox = round && thickness > 0 && borderColour.alpha === 1
    ? { x: x + inset, y: y + inset, width: width - inset * 2, height: height - inset * 2 }
    : { x, y, width, height };
  const gradientRadius = round ? Math.min(inner.width, inner.height) / 2 : radius;
  const solidRadius = round ? Math.min(solidBox.width, solidBox.height) / 2 : radius;
  const solids = [];
  const gradients = [];
  for (const paint of fillPaints(fill, defs, key, inner)) {
    if (paint.includes('url(')) {
      if (inner.width > 0 && inner.height > 0) gradients.push(rect(inner.x, inner.y, inner.width, inner.height, gradientRadius, paint));
    } else if (solidBox.width > 0 && solidBox.height > 0) {
      solids.push(rect(solidBox.x, solidBox.y, solidBox.width, solidBox.height, solidRadius, paint));
    }
  }
  // A round shape's gradient is a child of the bordered element, so it is painted after the border;
  // a box's is a layer under it.
  const pieces = (round ? [...solids, stroke, ...gradients] : [...solids, ...gradients, stroke]).filter(Boolean);

  // Rotation turns about the pivot, expressed as a percentage of the box — the same convention the
  // CSS renderer uses, and the one the knob pointer depends on.
  const rotation = num(geometry.rotation, 0);
  const transform = rotation
    ? ` transform="rotate(${rotation} ${fixed(x + width * (num(geometry.pivotX, 50) / 100))} ${fixed(y + height * (num(geometry.pivotY, 50) / 100))})"`
    : '';
  return wrapped(pieces, transform, num(geometry.opacity, 1));
}

/** `pieces` as one picture: turned and faded together, on the element itself when it is alone. */
function wrapped(pieces, transform, opacity) {
  if (!pieces.length) return '';
  const fade = opacity !== 1 ? ` opacity="${fixed(Math.max(0, Math.min(1, opacity)))}"` : '';
  if (!transform && !fade) return pieces.join('');
  if (pieces.length === 1) return pieces[0].replace(/\/>$/, `${fade}${transform}/>`);
  return `<g${fade}${transform}>${pieces.join('')}</g>`;
}

/* ------------------------------------------------------------------ the shapes that are not boxes */

// Each of these is the branch of InteractivePartRenderer that draws the shape live, written out as
// SVG in the part's own box, (0,0) at its top-left: `vectorShapeSvg` for a polygon, a line and an
// open path, the outline branch for a closed compound path. The fallbacks (a line with no border
// takes the fill's colour, then white; a stroke with no width is 2) are that renderer's, kept.

/** `rgba()` as the live renderer's cssColour writes a colour, as paint attributes. */
function paintAttributes(property, raw, fallback) {
  const colour = argb(raw, fallback);
  return ` ${property}="${colour.hex}" ${property}-opacity="${fixed(colour.alpha)}"`;
}

/** The stroke a shape with no inside is drawn with: its border, else its fill's colour, else white. */
function strokeOfOpenShape(fill, border) {
  const bordered = borderDraws(border);
  const raw = bordered ? (border.colour ?? 'FFFFFFFF') : (fill?.solidEnabled !== false ? (fill?.colour ?? 'FFFFFFFF') : 'FFFFFFFF');
  return { width: bordered ? Math.max(1, num(border.thickness, 1)) : 2, paint: paintAttributes('stroke', raw, '#FFFFFF') };
}

function shapePieces(emitter, part, width, height, defs, key) {
  const background = part._children.Background._children;
  const fill = background.Fill ?? {};
  const border = background.Border ?? {};
  // The live vector branch draws in a viewBox at least a pixel each way.
  const w = Math.max(1, width);
  const h = Math.max(1, height);

  if (emitter === 'line') {
    const stroke = strokeOfOpenShape(fill, border);
    return [`<line x1="0" y1="${h / 2}" x2="${w}" y2="${h / 2}"${stroke.paint} stroke-width="${stroke.width}" stroke-linecap="round"/>`];
  }

  if (emitter === 'openPolygon') {
    const stroke = strokeOfOpenShape(fill, border);
    const points = polygonToSvgPoints(partShape(part).polygonVerts, w, h, stroke.width / 2);
    return [`<polyline points="${points}" fill="none"${stroke.paint} stroke-width="${stroke.width}" stroke-linejoin="round" stroke-linecap="round"/>`];
  }

  if (emitter === 'openPath') {
    // The live element itself, attribute for attribute: the path data as it is stored, in 0..1 of
    // the box, scaled into the box inset by half the stroke, the stroke not scaled with it. Scaling
    // the numbers instead draws the same curve through a different rasteriser path, a pixel apart.
    const stroke = strokeOfOpenShape(fill, border);
    const inset = stroke.width / 2;
    const d = String(part.meta.pathData).trim();
    return [`<path d="${escapeText(d)}" transform="translate(${inset} ${inset}) scale(${Math.max(0.001, w - 2 * inset)} ${Math.max(0.001, h - 2 * inset)})"`
      + ` fill="none"${stroke.paint} stroke-width="${stroke.width}" stroke-linejoin="round" stroke-linecap="round" vector-effect="non-scaling-stroke"/>`];
  }

  if (emitter === 'outline') {
    // The fill layers, each clipped to the outline by the even-odd rule (BackgroundRenderer's
    // outline mode). No border: whyNotBakeable refuses one.
    const d = scalePathData(part.meta.pathData, width, height);
    if (!d) return [];
    return fillPaints(fill, defs, key, { x: 0, y: 0, width, height })
      .map((paint) => `<path d="${escapeText(d)}" fill-rule="evenodd"${paint}/>`);
  }

  // A closed polygon: its fill, and its stroke inside the box. With a gradient the live renderer
  // paints the fill on a box clipped to the same points and leaves the polygon its stroke.
  const strokeWidth = borderDraws(border) ? Math.max(1, num(border.thickness, 1)) : 0;
  const points = polygonToSvgPoints(partShape(part).polygonVerts, w, h, strokeWidth / 2);
  const stroke = strokeWidth > 0
    ? `${paintAttributes('stroke', border.colour ?? 'FFFFFFFF', '#FFFFFF')} stroke-width="${strokeWidth}" stroke-linejoin="round"`
    : '';
  const polygon = (paint) => `<polygon points="${points}"${paint}/>`;
  const gradient = fill.gradientEnabled === true && fill.gradient
    ? fillPaints({ ...fill, solidEnabled: false }, defs, key, { x: 0, y: 0, width, height })[0]
    : null;
  const solid = fill.solidEnabled !== false ? paintAttributes('fill', fill.colour ?? '00000000', '#000000') : ' fill="none"';
  if (!gradient) return [polygon(`${solid}${stroke}`)];
  return [polygon(solid), polygon(gradient), ...(stroke ? [polygon(` fill="none"${stroke}`)] : [])];
}

/** One bakeable part -> its elements, plus any gradient it needs pushed onto `defs`. */
function partElement(part, defs, index) {
  const layout = part._children.Layout;
  const emitter = emitterFor(part);
  if (!emitter) return '';
  if (emitter === 'box' || emitter === 'round') {
    return boxElement({
      x: layout.x, y: layout.y, width: layout.width, height: layout.height,
      rotation: layout.rotation, pivotX: layout.pivotX, pivotY: layout.pivotY,
      opacity: part.opacity,
    }, part._children.Background._children, defs, index, { round: emitter === 'round' });
  }

  const width = num(layout.width);
  const height = num(layout.height);
  if (!(width > 0 && height > 0)) return '';
  const pieces = shapePieces(emitter, part, width, height, defs, index);
  if (!pieces.length) return '';
  // Always a group: it is what puts the shape's own box at (0,0).
  const rotation = num(layout.rotation, 0);
  const turn = rotation
    ? ` rotate(${rotation} ${fixed(width * (num(layout.pivotX, 50) / 100))} ${fixed(height * (num(layout.pivotY, 50) / 100))})`
    : '';
  const opacity = num(part.opacity, 1);
  const fade = opacity !== 1 ? ` opacity="${fixed(Math.max(0, Math.min(1, opacity)))}"` : '';
  return `<g${fade} transform="translate(${num(layout.x)} ${num(layout.y)})${turn}">${pieces.join('')}</g>`;
}

/**
 * Compile an ordered list of `[name, part]` entries into one SVG document.
 *
 * Returns null when there is nothing worth baking — the caller then changes nothing, which is the
 * behaviour that makes this safe to switch on everywhere.
 */
export function partsToSvg(entries, width, height) {
  // One rect is a perfectly good drawing. Whether folding is WORTH it is the caller's judgement
  // (staticPartBaking's MIN_PARTS_TO_BAKE) — mixing that policy in here made the serializer refuse
  // inputs it understood perfectly well.
  if (!Array.isArray(entries) || entries.length < 1) return null;
  if (!(width > 0 && height > 0)) return null;

  const defs = [];
  const body = entries
    .slice()
    .sort((a, b) => num(a[1]?.zIndex, 0) - num(b[1]?.zIndex, 0))
    .map(([, part], index) => (part?.visible === false ? '' : partElement(part, defs, index)))
    .join('');
  if (!body) return null;

  return `<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}" viewBox="0 0 ${width} ${height}">`
    + (defs.length ? `<defs>${defs.join('')}</defs>` : '')
    + `${body}</svg>`;
}

/**
 * The SVG as a data URL, BASE64 rather than percent-encoded.
 *
 * Not a style preference. The document references its own gradients as `url(#g0)`, and
 * encodeURIComponent leaves parentheses alone — so the inner `)` closes the CSS `url(...)` early
 * and the browser gets a truncated document it fails to decode in silence. The first prototype
 * rendered a panel with every knob body missing and no error anywhere.
 */
export function svgToDataUrl(svg) {
  const base64 = typeof btoa === 'function'
    ? btoa(unescape(encodeURIComponent(svg)))
    : Buffer.from(svg, 'utf8').toString('base64');
  return `data:image/svg+xml;base64,${base64}`;
}
