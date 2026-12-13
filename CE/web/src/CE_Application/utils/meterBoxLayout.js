// meterBoxLayout.js — a bar meter's parts laid out in its own box.
//
// A meter drawn with its parts (models/meterDeviceParts.js) is designed in one fixed frame, 160 by
// 100, and editor/ControlAnatomy.svelte used to fit that frame into the control's box whole. That
// suits a picture: a needle dial, a counter. It does not suit a bar. The bar form's groove sits at
// 34 to 64 of the frame's 100, so a meter's usual box, 220 by 34, met the frame at 0.34 and drew a
// bar 49 by 10 in the middle of it; a progress bar's 220 by 20 drew one 29 by 6. Widening the box
// changed nothing, and 62 of the 66 sets on offer draw their meters with parts. (Found 2026-12-09,
// measured in the editor.)
//
// So a meter whose parts show the reading along a line (a fill, a slide, a row of lamps) is laid
// out in its box instead, as a button's form is where its caption does not fit
// (utils/anatomyLayout.js):
//
//   1. Which way it runs. Its Orientation (Meter.orientation) says, as it does for a meter drawn
//      plain: horizontal fills from the left, vertical from the foot. A design drawn the other way
//      (the column fills from its foot) is turned: reflected across the frame's diagonal, so its
//      left edge becomes its foot and its top its right side, a fill or a row of lamps from the left
//      fills from the foot, a scale's marks stand out from the same side of their line, and a
//      gradient across it turns with it. A drop shadow stays below: the light does not turn.
//   2. The drawing's own margins go: the box is the parts', not the frame's.
//   3. It fills the box across, at one scale, so its words and corners keep their size, and along
//      the reading it stretches: the stretch of drawing the reading runs over (a fill's length, a
//      row of lamps, a slide from start to end) takes up the extra length, and what lies beyond it
//      (a case's ends, a scale's overhang) keeps its size. A part that runs most of the drawing's
//      length (a groove, a fill, a scale, a case) grows with it; a small one (a cursor, a staff, a
//      lamp, a legend) keeps its size and moves with the point it stood at; a slide's travel ends
//      where its far end now is. A box too short for the drawing at that scale fits the drawing
//      whole instead, never squeezing it.
//
// The parts are not rewritten: their boxes are still percentages of the 160 by 100 design, as the
// Parts tab edits them. The layout is worked out where they are drawn (ControlAnatomy, and the layer
// export in utils/valueControlLayers.js, which must draw what the panel draws), and handed on as a
// copy of each part in a frame of the box's own proportions.
//
// A meter that is a picture keeps its proportions and is fitted whole, as the frame was, but cut to
// what it draws: one with a needle (a swing), an arc, figures in cells, a part turned in its box,
// nothing that moves with the reading, or parts that run different ways. The VU form's case fills
// 148 by 74 of the frame; fitted with the frame's margins, a box of its own shape drew it at three
// quarters of its size. A new meter drawn as a picture is inserted in a box of the picture's shape
// (meterPictureSize, stores/controls.js addControl), so it fills the box it lands in.

import { METER_DEVICE_PARTS, METER_FRAME } from '../models/meterDeviceParts.js';
import { deviceShapeOptions, deviceShapePath, devicePatternCells } from './deviceShapes.js';
import { transformPathData } from './svgPathScale.js';

const num = (value, fallback = 0) => {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
};
const r4 = (value) => Math.round(value * 10000) / 10000;
const pct = (value, of) => r4((value / of) * 100);

// A part that runs at least this much of the drawing's length stretches with it.
const LONG_SHARE = 0.5;

function visibleParts(parts) {
  return METER_DEVICE_PARTS.map((name) => [name, parts?.[name]]).filter(([, part]) => part?.visible === true);
}

function partBox(part) {
  const layout = part?._children?.Layout ?? {};
  return {
    x: (num(layout.x) / 100) * METER_FRAME.width,
    y: (num(layout.y) / 100) * METER_FRAME.height,
    w: Math.max(0, (num(layout.width) / 100) * METER_FRAME.width),
    h: Math.max(0, (num(layout.height) / 100) * METER_FRAME.height),
  };
}

// Which way one part shows the reading: 'x', 'y', null where it does not move with it, or false
// where it makes the meter a picture.
function partAxis(part) {
  const motion = String(part?.motion ?? 'none');
  const pattern = String(part?.pattern ?? 'solid');
  if (motion === 'swing' || pattern === 'arc' || pattern === 'digits') return false;
  if (num(part?._children?.Layout?.rotation) !== 0) return false;
  if (motion === 'fill') return ['top', 'bottom'].includes(String(part?.fillFrom ?? 'left')) ? 'y' : 'x';
  if (motion === 'light') return String(part?.lightFrom ?? 'left') === 'bottom' ? 'y' : 'x';
  if (motion === 'slide') {
    const dx = Math.abs((num(part?.travelX) / 100) * METER_FRAME.width);
    const dy = Math.abs((num(part?.travelY) / 100) * METER_FRAME.height);
    if (!(dx > 0) && !(dy > 0)) return null;
    return dx >= dy ? 'x' : 'y';
  }
  return null;
}

/**
 * Which way a meter drawn with its parts shows the reading in its own design: 'x' along, 'y' up, or
 * null when it is a picture the fixed frame keeps (a needle, a counter, nothing that moves, or
 * parts that run different ways).
 */
export function meterValueAxis(parts) {
  const axes = new Set();
  for (const [, part] of visibleParts(parts)) {
    const axis = partAxis(part);
    if (axis === false) return null;
    if (axis) axes.add(axis);
  }
  return axes.size === 1 ? [...axes][0] : null;
}

// Reflected across the frame's diagonal, from top left to bottom right of a frame `w` by `h`
// turned: the left edge to the foot, the top to the right side.
const flipBox = (box, frameW, frameH) => ({ x: frameH - box.y - box.h, y: frameW - box.x - box.w, w: box.h, h: box.w });
const FILL_TURNED = { left: 'bottom', right: 'top', top: 'right', bottom: 'left' };

// A part's box with what it reaches beyond it: its border's outer half, a slide's far end, lit cells
// moved by their travel, a drop shadow, and a scale's numerals.
function reachOf(part, box, travel) {
  const border = part?._children?.Background?._children?.Border ?? {};
  const edge = border.enabled === true ? Math.max(0, num(border.thickness)) / 2 : 0;
  let x0 = box.x - edge;
  let y0 = box.y - edge;
  let x1 = box.x + box.w + edge;
  let y1 = box.y + box.h + edge;
  const motion = String(part?.motion ?? 'none');
  if (motion === 'slide' || motion === 'light') {
    x0 = Math.min(x0, x0 + travel.x);
    x1 = Math.max(x1, x1 + travel.x);
    y0 = Math.min(y0, y0 + travel.y);
    y1 = Math.max(y1, y1 + travel.y);
  }
  const shadow = (num(part?.shadowOffset) + num(part?.shadowBlur)) / 100 * METER_FRAME.height;
  if (shadow > 0) y1 += shadow;
  if (String(part?.pattern ?? 'solid') === 'ticks' && part?.numerals === true) {
    // utils/meterParts.js scaleDrawing: a numeral `size` high, `gap` off the tick ends; three
    // characters wide at most, as near enough as this needs.
    const size = Math.max(1, num(part?.numeralSize, 7));
    const gap = Math.max(1, size * 0.35);
    const wide = size * 1.8;
    const inside = String(part?.numeralPlacement ?? 'outside') === 'inside';
    const reach = num(part?.majorLength, 100) / 100;
    if (box.w >= box.h) {
      x0 -= wide / 2;
      x1 += wide / 2;
      if (inside) y1 = Math.max(y1, box.y + box.h + gap + size);
      else y0 = Math.min(y0, box.y + box.h - box.h * reach - gap - size);
    } else {
      y0 -= size / 2;
      y1 += size / 2;
      if (inside) x0 = Math.min(x0, box.x - gap - wide);
      else x1 = Math.max(x1, box.x + box.w * reach + gap + wide);
    }
  }
  return { x0, y0, x1, y1 };
}

// A point turned `deg` about `pivot`, as a part's rotation turns it (utils/meterParts.js).
function turnPoint(point, deg, pivot) {
  if (!deg) return point;
  const r = (deg * Math.PI) / 180;
  const dx = point.x - pivot.x;
  const dy = point.y - pivot.y;
  return { x: pivot.x + dx * Math.cos(r) - dy * Math.sin(r), y: pivot.y + dx * Math.sin(r) + dy * Math.cos(r) };
}

// What a part turned in its box reaches: its box's corners, or for an arc of ticks the arc it draws
// and its numerals, turned about its pivot by its rotation and, for a needle, through its swing.
function turnedReach(part, box) {
  const rest = num(part?._children?.Layout?.rotation);
  const sweep = String(part?.motion ?? 'none') === 'swing' ? num(part?.swing) : 0;
  const pivot = { x: box.x + (num(part?.pivotX, 50) / 100) * box.w, y: box.y + (num(part?.pivotY, 50) / 100) * box.h };
  let points;
  if (String(part?.pattern ?? 'solid') === 'arc') {
    const size = Math.max(1, num(part?.numeralSize, 7));
    const outside = part?.numerals === true && String(part?.numeralPlacement ?? 'outside') !== 'inside';
    const radius = Math.min(box.w, box.h) / 2 + (outside ? Math.max(1, size * 0.35) + size * 1.4 : 0);
    const cx = box.x + box.w / 2;
    const cy = box.y + box.h / 2;
    const arc = num(part?.swing, 270);
    points = Array.from({ length: 25 }, (_, i) => {
      const a = ((i / 24) * arc * Math.PI) / 180;
      return { x: cx + Math.sin(a) * radius, y: cy - Math.cos(a) * radius };
    });
  } else {
    const border = part?._children?.Background?._children?.Border ?? {};
    const edge = border.enabled === true ? Math.max(0, num(border.thickness)) / 2 : 0;
    points = [[box.x - edge, box.y - edge], [box.x + box.w + edge, box.y - edge], [box.x + box.w + edge, box.y + box.h + edge], [box.x - edge, box.y + box.h + edge]]
      .map(([x, y]) => ({ x, y }));
  }
  const steps = sweep ? 12 : 0;
  const reached = [];
  for (let i = 0; i <= steps; i += 1) {
    const deg = rest + (steps ? (i / steps) * sweep : 0);
    for (const point of points) reached.push(turnPoint(point, deg, pivot));
  }
  return {
    x0: Math.min(...reached.map((q) => q.x)),
    y0: Math.min(...reached.map((q) => q.y)),
    x1: Math.max(...reached.map((q) => q.x)),
    y1: Math.max(...reached.map((q) => q.y)),
  };
}

const travelUnits = (part) => ({ x: (num(part?.travelX) / 100) * METER_FRAME.width, y: (num(part?.travelY) / 100) * METER_FRAME.height });

// Where a picture's parts draw, cut to the frame (it was always drawn cut to it), or null.
function pictureBounds(parts) {
  const reaches = visibleParts(parts).map(([, part]) => {
    const box = partBox(part);
    const turns = String(part?.motion ?? 'none') === 'swing' || String(part?.pattern ?? 'solid') === 'arc'
      || num(part?._children?.Layout?.rotation) !== 0;
    return turns ? turnedReach(part, box) : reachOf(part, box, travelUnits(part));
  });
  if (!reaches.length) return null;
  const x0 = Math.max(0, Math.min(...reaches.map((r) => r.x0)));
  const y0 = Math.max(0, Math.min(...reaches.map((r) => r.y0)));
  const x1 = Math.min(METER_FRAME.width, Math.max(...reaches.map((r) => r.x1)));
  const y1 = Math.min(METER_FRAME.height, Math.max(...reaches.map((r) => r.y1)));
  return x1 > x0 && y1 > y0 ? { x0, y0, x1, y1 } : null;
}

// A picture keeps its proportions and is fitted whole, as the frame was, but only what it draws:
// the frame's empty margins go, so a dial in a box of its own shape fills it.
function picturePlan(parts, width, height) {
  const bounds = pictureBounds(parts);
  if (!bounds) return null;
  const frame = { width: r4(bounds.x1 - bounds.x0), height: r4(bounds.y1 - bounds.y0) };
  const boxes = {};
  const travel = {};
  for (const [name, part] of visibleParts(parts)) {
    const box = partBox(part);
    boxes[name] = { x: box.x - bounds.x0, y: box.y - bounds.y0, w: box.w, h: box.h };
    travel[name] = travelUnits(part);
  }
  return { frame, axis: null, turned: false, picture: true, boxes, travel, cells: {}, scale: r4(Math.min(width / frame.width, height / frame.height)) };
}

/**
 * How a meter drawn with its parts lays out in a box `width` by `height` pixels, or null where
 * nothing is drawn or the box has no size. `orientation` is the meter's own (Meter.orientation;
 * 'arc', a plain meter's, runs along as 'horizontal' does).
 *
 * The plan: `frame`, the units the parts are drawn in, fitted whole into the box (for a bar meter
 * it is of the box's own proportions); `axis`, which way the reading runs in it ('x' or 'y', null
 * for a picture); `turned`, whether the design was drawn the other way; `picture`, a needle dial or
 * a counter, only cropped to what it draws; and for each part drawn, its `box` and its slide's
 * `travel` in those units. meterPartsInPlan hands the parts on in it.
 */
export function meterBoxPlan(parts, width, height, { orientation = 'horizontal' } = {}) {
  const w = num(width);
  const h = num(height);
  if (!(w > 0) || !(h > 0)) return null;
  const own = meterValueAxis(parts);
  if (!own) return picturePlan(parts, w, h);
  const axis = String(orientation) === 'vertical' ? 'y' : 'x';
  const turned = own !== axis;

  const items = visibleParts(parts).map(([name, part]) => {
    const plain = partBox(part);
    let travel = travelUnits(part);
    let box = plain;
    if (turned) {
      box = flipBox(plain, METER_FRAME.width, METER_FRAME.height);
      travel = { x: -travel.y, y: -travel.x };
    }
    const laid = turned ? turnedPart(part) : part;
    return { name, part: laid, box, travel, reach: reachOf(laid, box, travel) };
  });
  if (!items.length) return null;
  const x0 = Math.min(...items.map((item) => item.reach.x0));
  const y0 = Math.min(...items.map((item) => item.reach.y0));
  const x1 = Math.max(...items.map((item) => item.reach.x1));
  const y1 = Math.max(...items.map((item) => item.reach.y1));
  const along = axis === 'x';
  const longStart = along ? x0 : y0;
  const crossStart = along ? y0 : x0;
  const longLen = along ? x1 - x0 : y1 - y0;
  const crossLen = along ? y1 - y0 : x1 - x0;
  if (!(longLen > 0) || !(crossLen > 0)) return null;
  const boxLong = along ? w : h;
  const boxCross = along ? h : w;

  // Across, the drawing fills the box; along, it stretches to the box's length, or where the box is
  // too short for it at that scale, it fits whole and is centred across.
  let scale = boxCross / crossLen;
  let frameLong = boxLong / scale;
  let frameCross = crossLen;
  if (frameLong < longLen) {
    scale = boxLong / longLen;
    frameLong = longLen;
    frameCross = boxCross / scale;
  }
  const crossShift = (frameCross - crossLen) / 2;

  // Where the reading runs along the drawing: a fill's or a row of lamps' length, a slide's from
  // where it starts to where it ends. Only that stretches, so a case's ends and a scale's overhang
  // past it keep their size.
  let runStart = Infinity;
  let runEnd = -Infinity;
  for (const item of items) {
    const motion = String(item.part?.motion ?? 'none');
    const start = along ? item.box.x : item.box.y;
    const len = along ? item.box.w : item.box.h;
    if (motion === 'fill' || motion === 'light') {
      runStart = Math.min(runStart, start);
      runEnd = Math.max(runEnd, start + len);
    } else if (motion === 'slide') {
      const from = start + len / 2;
      const to = from + (along ? item.travel.x : item.travel.y);
      runStart = Math.min(runStart, from, to);
      runEnd = Math.max(runEnd, from, to);
    }
  }
  if (!(runEnd > runStart)) {
    runStart = longStart;
    runEnd = longStart + longLen;
  }
  const extra = frameLong - longLen;
  const runStretch = (runEnd - runStart + extra) / (runEnd - runStart);
  // A point along the drawing, in the frame's units from its start.
  const place = (u) => (u <= runStart ? u : u >= runEnd ? u + extra : runStart + (u - runStart) * runStretch) - longStart;

  const boxes = {};
  const travels = {};
  const cells = {};
  for (const item of items) {
    const { box, travel } = item;
    const start = along ? box.x : box.y;
    const len = along ? box.w : box.h;
    let newStart;
    let newLen = len;
    if (len >= LONG_SHARE * longLen && item.name !== 'legend') {
      newStart = place(start);
      newLen = place(start + len) - newStart;
    } else {
      newStart = place(start + len / 2) - len / 2;
    }
    const crossAt = (along ? box.y : box.x) - crossStart + crossShift;
    boxes[item.name] = along
      ? { x: newStart, y: crossAt, w: newLen, h: box.h }
      : { x: crossAt, y: newStart, w: box.w, h: newLen };
    // A slide runs along the stretched line, to where its far end now is; lit cells' own lift (a
    // block rising) does not stretch.
    const slides = String(item.part?.motion ?? 'none') === 'slide';
    const centre = start + len / 2;
    const alongTravel = along ? travel.x : travel.y;
    const moved = slides ? place(centre + alongTravel) - place(centre) : alongTravel;
    travels[item.name] = along ? { x: moved, y: travel.y } : { x: travel.x, y: moved };
    // Round lamps keep their shape: a row of them that stretches holds more of them, each the size
    // it was drawn, where square ones simply widen as a plain meter's segments do.
    const more = roundLampsAlong(item.part, along, newLen / len);
    if (more) cells[item.name] = more;
  }
  const frame = along ? { width: frameLong, height: frameCross } : { width: frameCross, height: frameLong };
  return { frame: { width: r4(frame.width), height: r4(frame.height) }, axis, turned, boxes, travel: travels, cells, scale: r4(scale) };
}

// Shapes the diagonal leaves as they are; any other is drawn reflected, as an outline of its own.
const SYMMETRIC_SHAPES = new Set(['rect', 'ellipse', 'diamond', 'ring']);
// (u, v) in a box's 0..1 to (1 - v, 1 - u): the diagonal reflection, for an outline drawn in 0..1.
const FLIP_UNIT = [0, -1, -1, 0, 1, 1];

// The part's shape reflected with its design: a pointer that pointed down at its scale points left
// at it, a pinked top edge runs down the right side. Drawn at the size of the part (or of one of its
// cells), reflected, and kept as a `path` outline in 0..1 of the turned box.
function turnedShape(part) {
  const kind = String(part?.shape ?? 'rect');
  if (SYMMETRIC_SHAPES.has(kind)) return null;
  if (kind === 'path') {
    const flip = (data) => (String(data ?? '').trim() ? transformPathData(data, FLIP_UNIT) : data);
    return { shapePath: flip(part.shapePath), shapePathOn: flip(part.shapePathOn) };
  }
  const box = partBox(part);
  const pattern = String(part?.pattern ?? 'solid');
  const cell = ['grid', 'columns', 'lines'].includes(pattern)
    ? devicePatternCells(pattern, 0, 0, box.w, box.h, { count: part.patternCount, rows: part.patternRows, cellWidth: part.cellWidth, cellHeight: part.cellHeight })[0]
    : { w: box.w, h: box.h };
  if (!(cell?.w > 0) || !(cell?.h > 0)) return null;
  const radius = num(part?._children?.Background?._children?.Corners?.radius);
  const d = deviceShapePath(kind, 0, 0, cell.w, cell.h, deviceShapeOptions(part, radius));
  if (!d) return null;
  return { shape: 'path', shapePath: transformPathData(d, [0, -1 / cell.w, -1 / cell.h, 0, 1, 1]), shapePathOn: '' };
}

// How many round lamps a row stretched `ratio` times along holds, or null where it is not one.
function roundLampsAlong(part, along, ratio) {
  if (!(ratio > 1.05) || String(part?.shape ?? 'rect') !== 'ellipse') return null;
  const pattern = String(part?.pattern ?? 'solid');
  const grow = (n) => Math.max(1, Math.min(64, Math.round(num(n, 1) * ratio)));
  if (along && (pattern === 'columns' || pattern === 'grid')) return { patternCount: grow(part.patternCount) };
  if (!along && pattern === 'lines') return { patternCount: grow(part.patternCount) };
  if (!along && pattern === 'grid') return { patternRows: grow(part.patternRows) };
  return null;
}

// The part's own settings turned with its design: what it fills or lights from, its rows and
// columns, its cells' share of them, its shape, and a gradient across it.
function turnedPart(part) {
  const next = { ...part, ...(turnedShape(part) ?? {}) };
  if (part?.fillFrom != null) next.fillFrom = FILL_TURNED[String(part.fillFrom)] ?? part.fillFrom;
  if (part?.lightFrom != null) next.lightFrom = String(part.lightFrom) === 'bottom' ? 'left' : 'bottom';
  const pattern = String(part?.pattern ?? 'solid');
  if (pattern === 'columns') next.pattern = 'lines';
  else if (pattern === 'lines') next.pattern = 'columns';
  else if (pattern === 'grid') {
    next.patternCount = part.patternRows;
    next.patternRows = part.patternCount;
  }
  next.cellWidth = part?.cellHeight ?? null;
  next.cellHeight = part?.cellWidth ?? null;
  const background = part?._children?.Background;
  const gradient = background?._children?.Fill?.gradient;
  if (gradient && typeof gradient === 'object') {
    const turnedGradient = { ...gradient };
    if (gradient.type === 'radial') {
      turnedGradient.centerX = 100 - num(gradient.centerY, 50);
      turnedGradient.centerY = 100 - num(gradient.centerX, 50);
      if (gradient.radiusX != null || gradient.radiusY != null) {
        turnedGradient.radiusX = gradient.radiusY;
        turnedGradient.radiusY = gradient.radiusX;
      }
    } else {
      // A direction (dx, dy) reflected across the diagonal is (-dy, -dx): the angle a becomes 90 - a.
      turnedGradient.angle = (((90 - num(gradient.angle, 180)) % 360) + 360) % 360;
    }
    next._children = {
      ...part._children,
      Background: { ...background, _children: { ...background._children, Fill: { ...background._children.Fill, gradient: turnedGradient } } },
    };
  }
  return next;
}

/**
 * The box a new meter drawn as a picture is inserted in (stores/controls.js addControl): its drawing
 * at the size it was designed, its 160 by 100 frame's margins gone, so a needle dial or a counter
 * fills the box it lands in instead of sitting small in a bar's 220 by 34. Null for a bar meter,
 * which lays itself out in any box (meterBoxPlan), and for a meter not drawn with its parts.
 */
export function meterPictureSize(parts) {
  if (meterValueAxis(parts)) return null;
  const bounds = pictureBounds(parts);
  return bounds ? { width: Math.round(bounds.x1 - bounds.x0), height: Math.round(bounds.y1 - bounds.y0) } : null;
}

/**
 * The parts as `plan` (meterBoxPlan) lays them out: each part drawn, a copy with its box and its
 * travel in the plan's frame, turned where the design was, its drop shadow the same size in the
 * drawing's units. Parts it does not draw are handed on as they are. The same plan lays out the
 * same meter's parts as a state styles them (their colours), so both draw alike.
 */
export function meterPartsInPlan(plan, parts) {
  if (!plan || !parts) return parts;
  const { frame } = plan;
  const out = { ...parts };
  for (const [name, box] of Object.entries(plan.boxes)) {
    const part = parts[name];
    if (!part) continue;
    const next = { ...(plan.turned ? turnedPart(part) : part), ...(plan.cells?.[name] ?? {}) };
    const travel = plan.travel[name] ?? { x: 0, y: 0 };
    next.travelX = pct(travel.x, frame.width);
    next.travelY = pct(travel.y, frame.height);
    // A drop shadow is a share of the frame's height: kept the same in units.
    if (num(part.shadowOffset)) next.shadowOffset = r4(num(part.shadowOffset) * METER_FRAME.height / frame.height);
    if (num(part.shadowBlur)) next.shadowBlur = r4(num(part.shadowBlur) * METER_FRAME.height / frame.height);
    const children = next._children ?? part._children ?? {};
    next._children = {
      ...children,
      Layout: {
        ...(children.Layout ?? {}),
        x: pct(box.x, frame.width),
        y: pct(box.y, frame.height),
        width: pct(box.w, frame.width),
        height: pct(box.h, frame.height),
      },
    };
    out[name] = next;
  }
  return out;
}

/**
 * A meter's parts laid out in its own box, as ControlAnatomy lays them out for its Transform's size
 * and its Orientation: `{ parts, frame }`, or null where nothing is laid out. For the rendered looks'
 * bake (utils/renderedLookCore.js renderedLookJobs, which can import nothing), so the images it makes
 * are the ones a laid-out housing or lamp asks for.
 */
export function meterLaidOut(control) {
  const children = control?._children ?? {};
  const parts = children.Parts?._children ?? {};
  const plan = meterBoxPlan(parts, num(children.Transform?.width, 100), num(children.Transform?.height, 100), { orientation: children.Meter?.orientation });
  return plan ? { parts: meterPartsInPlan(plan, parts), frame: plan.frame } : null;
}
