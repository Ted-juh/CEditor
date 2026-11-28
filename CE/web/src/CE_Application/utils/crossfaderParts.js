// crossfaderParts.js — what a crossfader's own parts (models/crossfaderDeviceParts.js) draw at a mix.
//
// Pure: the box each part takes along and across the travel, how much of it a fill shows, and that
// box on the control in pixels, turned for an upright crossfader. editor/CrossfaderDeviceParts.svelte
// paints it; the tests read it.

import { CROSSFADER_DEVICE_PARTS, CROSSFADER_PAD } from '../models/crossfaderDeviceParts.js';
import { crossfaderGains } from './crossfaderLayout.js';
import { devicePatternCells, deviceShapeOptions, deviceShapePath } from './deviceShapes.js';

function num(value, fallback = 0) {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
}
const clamp = (value, lo, hi) => Math.max(lo, Math.min(hi, value));

/**
 * The travel on a control `width` by `height` px: the inner box (CROSSFADER_PAD in), its length
 * along the handle's line and its width across it.
 */
export function crossfaderTravel(width, height, vertical = false, pad = CROSSFADER_PAD) {
  const p = Math.max(0, num(pad, CROSSFADER_PAD));
  const w = Math.max(1, num(width, 0) - p * 2);
  const h = Math.max(1, num(height, 0) - p * 2);
  return { vertical: vertical === true, x0: p, y0: p, w, h, length: vertical ? h : w, across: vertical ? w : h };
}

const along = (value, unit, travel) => (unit === 'px' ? num(value, 0) : (num(value, 0) / 100) * travel.length);
const across = (value, unit, travel) => (unit === 'px' ? num(value, 0) : (num(value, 0) / 100) * travel.across);

/**
 * The part's whole box at `mix`, in the travel's own terms: `a0`..`a1` along it from the A end,
 * `c0`..`c1` across it from its centre line.
 */
export function crossfaderPartBox(part, travel, mix) {
  const layout = part?._children?.Layout ?? {};
  const handleAt = clamp(num(mix, 0.5), 0, 1) * travel.length;
  const origin = String(part?.follows ?? '') === 'handle' ? handleAt : 0;
  const ax = origin + along(layout.x, layout.xUnit, travel);
  const length = Math.max(0, along(layout.width, layout.widthUnit, travel));
  const anchorX = String(layout.anchorX ?? 'left');
  const a0 = anchorX === 'center' ? ax - length / 2 : anchorX === 'right' ? ax - length : ax;
  const cy = across(layout.y, layout.yUnit, travel);
  const thickness = Math.max(0, across(layout.height, layout.heightUnit, travel));
  const anchorY = String(layout.anchorY ?? 'center');
  const c0 = anchorY === 'center' ? cy - thickness / 2 : anchorY === 'bottom' ? cy - thickness : cy;
  return { a0, a1: a0 + length, c0, c1: c0 + thickness };
}

/**
 * How much of its box a part shows at `mix` on a travel `length` long: all of it, or with `motion`
 * 'fill' from its `fillFrom` end as far as the handle (`source` 'mix') or as a side's gain under
 * `law` ('gainA', 'gainB').
 */
export function crossfaderShownBox(part, box, mix, length, law = 'equalPower') {
  if (String(part?.motion ?? 'none') !== 'fill') return box;
  const fromEnd = String(part?.fillFrom ?? 'start') === 'end';
  const source = String(part?.source ?? 'mix');
  if (source === 'gainA' || source === 'gainB') {
    const gains = crossfaderGains(mix, law);
    const share = clamp(source === 'gainA' ? gains.a : gains.b, 0, 1) * (box.a1 - box.a0);
    return fromEnd ? { ...box, a0: box.a1 - share } : { ...box, a1: box.a0 + share };
  }
  // Up to the handle: the A side's fill ends under it, the B side's starts there.
  const handleAt = clamp(num(mix, 0.5), 0, 1) * num(length, 0);
  const at = clamp(handleAt, box.a0, box.a1);
  return fromEnd ? { ...box, a0: at } : { ...box, a1: at };
}

/** A box along and across the travel, as a rectangle on the control in px. */
export function crossfaderScreenRect(box, travel) {
  const half = travel.across / 2;
  if (travel.vertical) {
    return { x: travel.x0 + half + box.c0, y: travel.y0 + travel.length - box.a1, w: box.c1 - box.c0, h: box.a1 - box.a0 };
  }
  return { x: travel.x0 + box.a0, y: travel.y0 + half + box.c0, w: box.a1 - box.a0, h: box.c1 - box.c0 };
}

/**
 * What `part` draws at `mix` on a crossfader `width` by `height` px: its rectangle on the control
 * (`box`, the part's whole box; `shown`, what a fill shows of it) and its outline there as path data,
 * repeated in its pattern's cells. Empty when nothing of it shows.
 */
export function crossfaderPartDrawing(part, { width, height, vertical = false, mix = 0.5, law = 'equalPower' } = {}) {
  const travel = crossfaderTravel(width, height, vertical);
  const whole = crossfaderPartBox(part, travel, mix);
  const shownAlong = crossfaderShownBox(part, whole, mix, travel.length, law);
  const box = crossfaderScreenRect(whole, travel);
  const shown = crossfaderScreenRect(shownAlong, travel);
  if (!(shown.w > 0) || !(shown.h > 0)) return { box, shown, d: '' };
  const radius = Math.max(0, num(part?._children?.Background?._children?.Corners?.radius, 0));
  const options = deviceShapeOptions(part, radius);
  const cells = devicePatternCells(String(part?.pattern ?? 'solid'), shown.x, shown.y, shown.w, shown.h, {
    count: part?.patternCount, rows: part?.patternRows, cellWidth: part?.cellWidth, cellHeight: part?.cellHeight,
  });
  const d = cells.map((cell) => deviceShapePath(String(part?.shape ?? 'rect'), cell.x, cell.y, cell.w, cell.h, options)).filter(Boolean).join(' ');
  return { box, shown, d };
}

/** The parts a crossfader draws, in drawing order: those turned on, by their z-index. */
export function crossfaderDrawnParts(parts = {}) {
  return CROSSFADER_DEVICE_PARTS
    .map((name) => [name, parts?.[name]])
    .filter(([, part]) => part?.visible === true)
    .sort((a, b) => num(a[1].zIndex, 0) - num(b[1].zIndex, 0));
}

/** The travel of `control` as it is placed: its Transform's size, its orientation. */
export function crossfaderTravelOf(control) {
  const transform = control?._children?.Transform ?? {};
  const vertical = String(control?._children?.Crossfader?.orientation ?? '') === 'vertical';
  return crossfaderTravel(num(transform.width, 200), num(transform.height, 44), vertical);
}

/**
 * `value` in `from` ('percent' or 'px') as the same distance in `to`, on a span `span` px long: the
 * travel's length for a position or length along it, its width for one across it. Rounded to 0.01.
 */
export function convertCrossfaderUnit(value, from, to, span) {
  const v = num(value, 0);
  if (from === to) return v;
  const s = Math.max(1, num(span, 1));
  const px = from === 'px' ? v : (v / 100) * s;
  return Math.round((to === 'px' ? px : (px / s) * 100) * 100) / 100;
}
