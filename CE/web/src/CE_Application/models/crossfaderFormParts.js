// crossfaderFormParts.js — a crossfader's handle styles, as the crossfader's own parts.
//
// The crossfader drew one of five handles in code (editor/CrossfaderRenderer.svelte): the plain
// default cap, a round knob with a dot, a ring, a blade and a block, the last two with a drop shadow,
// a highlight and a grip line. With the groove's thickness, the handle's size and the gain bars that
// was all of its look. Forms become parts (docs/design/changeable-control-sets.md, piece B): each
// style here is a family patch of the crossfader's parts (models/crossfaderDeviceParts.js), so every
// shape, size and colour of it is a property.
//
// The sizes are the drawing's own, in px: the groove `trackSize` thick, the handle `handleSize`
// across the travel and, along it, 0.68 of that (default), as wide (round, ring) or 12 or 22 px (blade,
// block). The colours are the crossfader's five: a set passes its roles, Convert to Parts the
// control's own fields.

export const CROSSFADER_HANDLE_STYLES = ['default', 'round', 'ring', 'blade', 'block'];

/**
 * The Crossfader section's fields the parts are made from, and their factory values
 * (models/sectionDefaults.js). A set's parts apply only where a crossfader still holds the set's
 * values for all of them (controlSetCoverage.js, `partsOnlyWhere`).
 */
export const CROSSFADER_LOOK_FIELDS = ['handleStyle', 'trackSize', 'handleSize', 'showGains', 'trackColour', 'fillAColour', 'fillBColour', 'handleColour', 'detentColour'];
export const CROSSFADER_FACTORY_LOOK = Object.freeze({
  handleStyle: 'default', trackSize: 10, handleSize: 14, showGains: false,
  trackColour: 'FF1B1B1B', fillAColour: 'FF5B9BD5', fillBColour: 'FFF2994A', handleColour: 'FFF2F2F2', detentColour: '55FFFFFF',
});

/** The colours the recipes paint with, by default a set's roles; the detent's is the factory's. */
export const CROSSFADER_ROLE_COLOURS = Object.freeze({
  track: '{control.track}', fillA: '{control.fill}', fillB: '{control.range}', handle: '{control.cap}', detent: '55FFFFFF',
});

const r2 = (value) => Math.round(value * 100) / 100;

/** A part's box along and across the travel (see models/crossfaderDeviceParts.js). */
function layout({ x = 0, xUnit = 'percent', width, widthUnit = 'px', y = 0, yUnit = 'px', height, anchorX = 'left', anchorY = 'center' }) {
  return {
    'Layout.x': r2(x), 'Layout.xUnit': xUnit, 'Layout.width': r2(width), 'Layout.widthUnit': widthUnit,
    'Layout.y': r2(y), 'Layout.yUnit': yUnit, 'Layout.height': r2(height), 'Layout.heightUnit': 'px',
    'Layout.anchorX': anchorX, 'Layout.anchorY': anchorY, 'Layout.rotation': 0,
  };
}

/** Everything a part paints with, so that a style switched to another keeps nothing of the last. */
function paint(colour, { opacity = 1, radius = 0, border = null, shape = 'rect', shadow = null } = {}) {
  return {
    visible: true,
    shape,
    shapeDepth: 20,
    shapePath: '',
    pattern: 'solid',
    opacity,
    'Background.Fill.colour': colour,
    'Background.Fill.gradientEnabled': false,
    'Background.Border.enabled': !!border,
    'Background.Border.colour': border?.colour ?? 'FF000000',
    'Background.Border.thickness': border?.width ?? 1,
    'Background.Corners.radius': r2(radius),
    shadowOffsetX: shadow?.x ?? 0,
    shadowOffset: shadow?.y ?? 0,
    shadowBlur: 0,
    shadowColour: shadow?.colour ?? '',
  };
}

const hidden = { visible: false };

/** What rides the handle in each style: the handle itself, its highlight and its grip. */
function handleParts(style, hs, colours) {
  if (style === 'round') {
    return {
      handle: { ...paint(colours.handle, { shape: 'ellipse', border: { colour: colours.handle, width: 1 } }), ...layout({ xUnit: 'px', width: hs, height: hs, anchorX: 'center' }) },
      shine: hidden,
      grip: { ...paint(colours.fillA, { shape: 'ellipse' }), ...layout({ xUnit: 'px', width: 4, height: 4, anchorX: 'center' }) },
    };
  }
  if (style === 'ring') {
    return {
      handle: { ...paint(colours.track, { shape: 'ellipse', border: { colour: colours.handle, width: 3 } }), ...layout({ xUnit: 'px', width: hs, height: hs, anchorX: 'center' }) },
      shine: hidden,
      grip: hidden,
    };
  }
  if (style === 'blade' || style === 'block') {
    const length = style === 'blade' ? 12 : 22;
    return {
      // A cap on a drop shadow 2 px right and 3 px down, as the drawing's lamp from the top left.
      handle: {
        ...paint(colours.handle, { radius: 2, border: { colour: colours.track, width: 1 }, shadow: { x: 2, y: 3, colour: '66000000' } }),
        ...layout({ xUnit: 'px', width: length, height: hs, anchorX: 'center' }),
      },
      // A highlight on its top third, 2 px in.
      shine: { ...paint('FFFFFFFF', { opacity: 0.3, radius: 1 }), ...layout({ xUnit: 'px', width: Math.max(1, length - 4), y: -hs / 2 + 2, height: Math.max(1, hs / 3), anchorX: 'center', anchorY: 'top' }) },
      // A grip line across it in the A side's colour, 3 px short of each end.
      grip: { ...paint(colours.fillA), ...layout({ xUnit: 'px', width: length - 6, height: 2, anchorX: 'center' }) },
    };
  }
  // The default cap: 0.68 of its size along the travel, a dark edge.
  return {
    handle: { ...paint(colours.handle, { radius: 3, border: { colour: '80000000', width: 1 } }), ...layout({ xUnit: 'px', width: hs * 0.68, height: hs, anchorX: 'center' }) },
    shine: hidden,
    grip: hidden,
  };
}

/**
 * The family patch that draws a crossfader in handle `style` with its own parts. `trackSize` and
 * `handleSize` are the Crossfader section's (px), `showGains` its gain bars, `colours` the five it
 * paints with (CROSSFADER_ROLE_COLOURS by default). Every part is written, on or off.
 */
export function crossfaderStyleFamily(style, { trackSize = 10, handleSize = 14, showGains = false, colours = {} } = {}) {
  const c = { ...CROSSFADER_ROLE_COLOURS, ...Object.fromEntries(Object.entries(colours).filter(([, v]) => String(v ?? '').trim())) };
  const ts = Math.max(2, Number(trackSize) || 10);
  const hs = Math.max(6, Number(handleSize) || 14);
  const kind = CROSSFADER_HANDLE_STYLES.includes(String(style)) ? String(style) : 'default';
  const groove = layout({ width: 100, widthUnit: 'percent', height: ts });
  const gain = (side) => (showGains === true
    ? { ...paint(side === 'A' ? c.fillA : c.fillB),
      ...layout(side === 'A'
        ? { width: 50, widthUnit: 'percent', y: 50, yUnit: 'percent', height: 3, anchorY: 'bottom' }
        : { x: 100, width: 50, widthUnit: 'percent', y: 50, yUnit: 'percent', height: 3, anchorX: 'right', anchorY: 'bottom' }) }
    : hidden);
  return {
    component: {},
    parts: {
      track: { ...paint(c.track, { radius: ts / 2 }), ...groove },
      fillA: { ...paint(c.fillA, { opacity: 0.85, radius: ts / 2 }), ...groove, motion: 'fill', fillFrom: 'start', source: 'mix' },
      fillB: { ...paint(c.fillB, { opacity: 0.85, radius: ts / 2 }), ...groove, motion: 'fill', fillFrom: 'end', source: 'mix' },
      detent: { ...paint(c.detent), ...layout({ x: 50, width: 1.5, height: ts + 4, anchorX: 'center' }) },
      gainA: { ...gain('A'), ...(showGains === true ? { motion: 'fill', fillFrom: 'start', source: 'gainA' } : {}) },
      gainB: { ...gain('B'), ...(showGains === true ? { motion: 'fill', fillFrom: 'end', source: 'gainB' } : {}) },
      ...handleParts(kind, hs, c),
    },
  };
}

/**
 * The patch Convert to Parts writes on `control`: its own handle style, sizes, gain bars and colours
 * as its parts, every part on or off. The Crossfader section's look fields stay as they are, for
 * the day the parts are turned off again.
 */
export function crossfaderAsPartsPatch(control) {
  const x = control?._children?.Crossfader ?? {};
  const family = crossfaderStyleFamily(String(x.handleStyle ?? 'default'), {
    trackSize: x.trackSize,
    handleSize: x.handleSize,
    showGains: x.showGains === true,
    colours: { track: x.trackColour, fillA: x.fillAColour, fillB: x.fillBColour, handle: x.handleColour, detent: x.detentColour },
  });
  const patch = { ...family.component };
  for (const [part, values] of Object.entries(family.parts)) {
    for (const [path, value] of Object.entries(values)) patch[`Parts.${part}.${path}`] = value;
  }
  return patch;
}
