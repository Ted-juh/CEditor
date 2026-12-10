/**
 * shadowCast.js — when a control's shadows and bevel can be cast from a still silhouette instead of
 * filtering the live control on every repaint.
 *
 * Every paint of a surface's shadow filter (ShadowFilter.svelte) is made from its source's ALPHA
 * alone: spread, blurred, moved, tinted, then laid under the source (an outer shadow) or over it,
 * kept inside it (an inner one, and both halves of a bevel). Its colours never enter. So where the
 * alpha of what a surface wraps is known and does not change, the same paints can be cast from a
 * silhouette of that shape, one under the live content and one over it, and the content itself
 * left unfiltered (EffectSurfaceActive, `castShape`). Same arithmetic, same pixels.
 *
 * Why bother: WebKitGTK, which the app and plug-in run on off Windows, does not composite, and a
 * filter on an element re-runs over the whole element whenever anything inside it repaints. An XY
 * pad redraws itself every frame while it moves (a demo, a trail, a hand), and three of them in a
 * set that gives the pad a bevel and a shadow — the Components showcase's Demo panel, Laboratory —
 * drew 13 frames a second; without the filter, 62. Cast from a silhouette, the two filtered layers
 * never change, and are drawn once. (Measured with browser-checks/webkitgtk/joystickMotion.js.)
 *
 * The silhouette is only offered where the alpha is known:
 *
 *   - a background that paints its shape opaque and nothing outside it (materialLight.js's rule,
 *     the one the material's light is laid over), with no shadow or blur of its own to spread
 *     its coverage: the silhouette is that shape;
 *   - no background at all: what the control draws itself, if its renderer says (the pad's own
 *     rectangle, filled and stroked as it is drawn: joystickLayout.js, joystickSilhouette);
 *   - anything else, a translucent fill, a border alone, a blurred background: none, and the live
 *     filter stays.
 */
import { backgroundOpaqueInShape } from './materialLight.js';
import { cornersNeedClipPath, visibleFillLayers } from './plainFillCSS.js';
import { normalizeCorner } from './cornerNormalization.js';
import { hasSurfaceEffects, surfaceShadows } from './surfaceEffects.js';
import { hasPatterns } from './patternLayers.js';

/** Whether a surface's effects leave its coverage as it is: no shadow, bevel or blur of its own. */
export function keepsCoverage(effects) {
  if (!effects) return true;
  if (surfaceShadows(effects).length) return false;
  return !(Number(effects._children?.Filters?.blur) > 0);
}

/** Whether a background's border draws anything. */
function drawsBorder(border) {
  if (!border?.enabled) return false;
  const sides = border.linked !== false ? [border] : ['top', 'right', 'bottom', 'left'].map((side) => border[side]).filter(Boolean);
  return sides.some((side) => side.style !== 'none' && Number(side.thickness ?? 0) > 0);
}

/**
 * The silhouette of a control's background, a part (below) filling the control's box:
 *   { empty: true }   it draws nothing, so the control's alpha is whatever its renderer draws
 *   { part }          it paints this rounded box opaque and nothing outside it
 *   null              neither, or a shape only a clip-path draws (chamfered, inward corners)
 */
export function backgroundSilhouette(background, width, height) {
  if (!background || !(width > 0 && height > 0)) return null;
  const fill = background._children?.Fill;
  const border = background._children?.Border;
  const layers = visibleFillLayers(background);
  if (!layers.length && !drawsBorder(border) && !hasPatterns(background)) return { empty: true };
  if (!keepsCoverage(background._children?.Effects)) return null;
  const opaque = backgroundOpaqueInShape({
    fill,
    visibleLayers: layers,
    layerHasEffects: (id) => hasSurfaceEffects(fill?._children?.[`${id[0].toUpperCase()}${id.slice(1)}Effects`]),
    borderHasEffects: hasSurfaceEffects(border?._children?.Effects),
  });
  const corners = background._children?.Corners;
  if (!opaque || cornersNeedClipPath(corners)) return null;
  // The radii fillShapeCSS gives the fill as `border-radius`.
  const radius = (pos) => { const c = normalizeCorner(corners, pos); return c.radius > 0 && c.style === 'rounded' && c.direction !== 'inward' ? c.radius : 0; };
  return { part: { x: 0, y: 0, width, height, radii: ['tl', 'tr', 'br', 'bl'].map(radius), stroke: 0 } };
}

let castEnabled = true;
/** Whether controls cast their shadows at all. Off filters them live, as before (for comparisons);
 *  read as a control is drawn, so it holds for the controls drawn after it is set. */
export function setShadowCastEnabled(enabled) { castEnabled = enabled !== false; }

/**
 * The silhouette a control's shadows can be cast from — `{ parts }`, whose union it is — or null
 * for the live filter. A part is a rounded rectangle, `{ x, y, width, height, radii: [tl, tr, br,
 * bl], stroke }`, filled opaque, `stroke` the alpha of a 1px edge drawn on it (0 for none). `own`
 * is what the control's renderer draws itself, as such a part (or null when it cannot say: a
 * translucent pad); it is part of the silhouette over an opaque background too, as a pad can
 * reach past a background's rounded corners. `filtered` says the control's content carries filters
 * of its own (a blur would spread its alpha).
 */
export function shadowCastShape({ background, own = null, width, height, filtered = false }) {
  if (filtered || !castEnabled) return null;
  const shape = background ? backgroundSilhouette(background, width, height) : { empty: true };
  if (!shape) return null;
  if (shape.empty) return own ? { parts: [own] } : null;
  return { parts: own ? [shape.part, own] : [shape.part] };
}

/** A part's outline as SVG path data, its radii clamped as CSS clamps a border-radius. */
export function silhouettePath({ x, y, width: w, height: h, radii = [0, 0, 0, 0] }) {
  const [tl0, tr0, br0, bl0] = radii.map((r) => Math.max(0, Number(r) || 0));
  const f = Math.min(1, ...[[tl0 + tr0, w], [bl0 + br0, w], [tl0 + bl0, h], [tr0 + br0, h]].map(([sum, side]) => (sum > 0 ? side / sum : 1)));
  const [tl, tr, br, bl] = [tl0, tr0, br0, bl0].map((r) => r * f);
  const n = (v) => +v.toFixed(3);
  const arc = (r, ex, ey) => (r > 0 ? ` A ${n(r)} ${n(r)} 0 0 1 ${n(ex)} ${n(ey)}` : ` L ${n(ex)} ${n(ey)}`);
  return `M ${n(x + tl)} ${n(y)} H ${n(x + w - tr)}${arc(tr, x + w, y + tr)} V ${n(y + h - br)}${arc(br, x + w - br, y + h)}`
    + ` H ${n(x + bl)}${arc(bl, x, y + h - bl)} V ${n(y + tl)}${arc(tl, x + tl, y)} Z`;
}

/** The parts as SVG markup, in a group the filter `filterId` is applied to (the raster draws it). */
export function silhouetteMarkup(parts, filterId) {
  return `<g filter="url(#${filterId})">${parts.map((part) => `<path d="${silhouettePath(part)}" fill="#000"`
    + (part.stroke > 0 ? ` stroke="rgba(0,0,0,${+Number(part.stroke).toFixed(4)})" stroke-width="1"` : '') + '/>').join('')}</g>`;
}

/** How far a set of shadows reaches past the box they are cast from (ShadowFilter's region). */
export function shadowReach(shadows) {
  return Math.max(1, ...shadows.map((s) => Math.abs(s.x) + Math.abs(s.y) + Math.abs(s.spread) + s.blur * 3));
}
