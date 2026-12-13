// ribbonParts.js — what a ribbon's own parts (models/ribbonDeviceParts.js) draw at a value.
//
// Pure: the box each part takes along and across the travel (as a crossfader's part does:
// utils/crossfaderParts.js), what a fill shows of it, the box on the control in px, turned for an
// upright ribbon, and a realistic wheel's grip lines. editor/RibbonDeviceParts.svelte paints it.

import { RIBBON_DEVICE_PARTS, RIBBON_PAD } from '../models/ribbonDeviceParts.js';
import { crossfaderPartBox, crossfaderScreenRect } from './crossfaderParts.js';
import { ribbonGeometry, wheelRidges } from './ribbonLayout.js';
import { devicePatternCells, deviceShapeOptions, deviceShapePath } from './deviceShapes.js';

function num(value, fallback = 0) {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
}
const clamp = (value, lo, hi) => Math.max(lo, Math.min(hi, value));

/**
 * The travel of a ribbon `width` by `height` px: the box the renderer and the drag use
 * (utils/ribbonLayout.js ribbonGeometry, 8 px in, less room for a caption or readout it draws), its
 * length along the value and its width across.
 */
export function ribbonTravel(width, height, control = null, vertical = true) {
  const g = ribbonGeometry(width, height, RIBBON_PAD, control);
  return { vertical, x0: g.x0, y0: g.y0, w: g.w, h: g.h, length: vertical ? g.h : g.w, across: vertical ? g.w : g.h };
}

/** Whether `part` is drawn in this state: bipolar or not, touched or not (with the glow on). */
export function ribbonPartShown(part, { bipolar = false, touched = false, glow = true } = {}) {
  if (part?.visible !== true) return false;
  if (part.onlyBipolar === true && !bipolar) return false;
  const lit = touched && glow;
  const touch = String(part.touch ?? 'always');
  if (touch === 'only') return lit;
  if (touch === 'never') return !lit;
  return true;
}

/**
 * What `part` draws at `value` (0 to 1) on a ribbon `width` by `height` px: its whole box and what it
 * shows of it on the control in px, its outline as path data (in its pattern's cells, or its own
 * outline under a wheel's grip lines, which it clips), the grip lines, its corner and its opacity.
 */
export function ribbonPartDrawing(part, { width, height, control = null, vertical = true, value = 0.5, bipolar = false, touched = false } = {}) {
  const travel = ribbonTravel(width, height, control, vertical);
  const v = clamp(num(value, 0.5), 0, 1);
  const raw = crossfaderPartBox(part, travel, v);
  const growA = num(part?.growAlong, 0);
  const growC = num(part?.growAcross, 0);
  const whole = { a0: raw.a0 - growA, a1: raw.a1 + growA, c0: raw.c0 - growC, c1: raw.c1 + growC };
  let shown = whole;
  if (String(part?.motion ?? 'none') === 'fill') {
    const at = clamp(v * travel.length, whole.a0, whole.a1);
    const from = String(part?.fillFrom ?? 'start');
    const origin = from === 'origin' ? clamp((bipolar ? 0.5 : 0) * travel.length, whole.a0, whole.a1) : from === 'end' ? whole.a1 : whole.a0;
    shown = { ...whole, a0: Math.min(origin, at), a1: Math.max(origin, at) };
  }
  const box = crossfaderScreenRect(whole, travel);
  const rect = crossfaderScreenRect(shown, travel);
  const corners = num(part?._children?.Background?._children?.Corners?.radius, 0);
  const radius = String(part?.cornerUnit ?? 'px') === 'percent' ? (corners / 100) * Math.min(box.w, box.h) : corners;
  const touchedOpacity = part?.activeOpacity != null && String(part?.pattern ?? '') !== 'ridges' ? num(part.activeOpacity, 1) : null;
  const opacity = touched && touchedOpacity != null ? touchedOpacity : num(part?.opacity, 1);
  const out = { box, shown: rect, radius, opacity, d: '', lines: [] };
  if (!(rect.w > 0) || !(rect.h > 0)) return out;
  const options = deviceShapeOptions(part, radius);
  const pattern = String(part?.pattern ?? 'solid');
  if (pattern === 'ridges') {
    // The wheel's own outline, which clips them, and the lines: across the part, where the cylinder
    // turned by the value puts them (utils/ribbonLayout.js wheelRidges), each with its highlight.
    out.d = deviceShapePath(String(part?.shape ?? 'rect'), rect.x, rect.y, rect.w, rect.h, options);
    const count = num(part?.patternCount, 0) > 0 ? Math.round(num(part.patternCount, 0)) : Math.max(6, Math.round(travel.length / 6));
    const front = num(part?.opacity, 1);
    const edge = part?.edgeOpacity != null ? num(part.edgeOpacity, 0) : front;
    const lightFront = part?.activeOpacity != null ? num(part.activeOpacity, 0) : 0;
    const lightEdge = part?.activeEdgeOpacity != null ? num(part.activeEdgeOpacity, 0) : lightFront;
    for (const ridge of wheelRidges(v, count)) {
      if (!(ridge.pos > 0.02 && ridge.pos < 0.98)) continue;
      const dark = edge + (front - edge) * ridge.shade;
      const light = lightEdge + (lightFront - lightEdge) * ridge.shade;
      if (vertical) {
        const y = rect.y + ridge.pos * rect.h;
        out.lines.push({ x1: rect.x, y1: y, x2: rect.x + rect.w, y2: y, opacity: dark, light: false });
        out.lines.push({ x1: rect.x, y1: y + 0.9, x2: rect.x + rect.w, y2: y + 0.9, opacity: light, light: true });
      } else {
        const x = rect.x + ridge.pos * rect.w;
        out.lines.push({ x1: x, y1: rect.y, x2: x, y2: rect.y + rect.h, opacity: dark, light: false });
        out.lines.push({ x1: x + 0.9, y1: rect.y, x2: x + 0.9, y2: rect.y + rect.h, opacity: light, light: true });
      }
    }
    return out;
  }
  const cells = devicePatternCells(pattern, rect.x, rect.y, rect.w, rect.h, {
    count: part?.patternCount, rows: part?.patternRows, cellWidth: part?.cellWidth, cellHeight: part?.cellHeight,
  });
  out.d = cells.map((cell) => deviceShapePath(String(part?.shape ?? 'rect'), cell.x, cell.y, cell.w, cell.h, options)).filter(Boolean).join(' ');
  return out;
}

/** The parts a ribbon draws in this state, in drawing order, by their z-index. */
export function ribbonDrawnParts(parts = {}, state = {}) {
  return RIBBON_DEVICE_PARTS
    .map((name) => [name, parts?.[name]])
    .filter(([, part]) => ribbonPartShown(part, state))
    .sort((a, b) => num(a[1].zIndex, 0) - num(b[1].zIndex, 0));
}

/** A gradient's angle on a ribbon: the horizontal ribbon's, turned with an upright one. */
export function ribbonGradientAngle(angle, vertical) {
  return num(angle, 180) - (vertical ? 90 : 0);
}

/** The travel of `control` as it is placed: its Transform's size, its orientation (upright unless set). */
export function ribbonTravelOf(control) {
  const transform = control?._children?.Transform ?? {};
  const vertical = String(control?._children?.Ribbon?.orientation ?? 'vertical') === 'vertical';
  return ribbonTravel(num(transform.width, 44), num(transform.height, 150), control, vertical);
}
