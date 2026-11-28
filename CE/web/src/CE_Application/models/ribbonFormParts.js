// ribbonFormParts.js — a ribbon's three styles, as its own parts.
//
// A ribbon, pitch wheel or mod wheel drew one of three looks in code (editor/RibbonRenderer.svelte):
// a flat touch strip with a fill and a line at the value; a flat wheel, shaded across, with a notch;
// and a realistic wheel in a slot, glossed, with grip lines that scroll as it turns, darkened at its
// ends, and a rim. Forms become parts (docs/design/changeable-control-sets.md, piece B): each style
// here is a family patch of the ribbon's parts (models/ribbonDeviceParts.js).
//
// The numbers are the drawing's own: a strip's corners 18% of its shorter side and a wheel's 28%, the
// slot 2 px round the wheel, the notch twice the indicator size along and 1 px short of the wheel's
// sides, the strip's touch glow a band 20 px along. The colours are the Ribbon section's five: a set
// passes its roles, Convert to Parts the control's own fields.

export const RIBBON_STYLES = ['ribbon', 'wheel', 'wheel3d'];

/** The Ribbon section's fields the parts are made from, for a set's `partsOnlyWhere`. */
export const RIBBON_LOOK_FIELDS = ['style', 'indicatorSize', 'trackColour', 'fillColour', 'indicatorColour', 'glowColour', 'wheelColour'];

export const RIBBON_ROLE_COLOURS = Object.freeze({
  track: '{control.track}', fill: '{control.fill}', indicator: '{control.cap}', glow: '{accent}', wheel: '{control.body}',
});

const r2 = (value) => Math.round(value * 100) / 100;

function layout({ x = 0, xUnit = 'percent', width = 100, widthUnit = 'percent', y = 0, height = 100, heightUnit = 'percent', anchorX = 'left' } = {}) {
  return {
    'Layout.x': r2(x), 'Layout.xUnit': xUnit, 'Layout.width': r2(width), 'Layout.widthUnit': widthUnit,
    'Layout.y': r2(y), 'Layout.yUnit': 'px', 'Layout.height': r2(height), 'Layout.heightUnit': heightUnit,
    'Layout.anchorX': anchorX, 'Layout.anchorY': 'center', 'Layout.rotation': 0,
  };
}
const whole = layout();
const onValue = (width) => ({ follows: 'handle', ...layout({ xUnit: 'px', width, widthUnit: 'px', anchorX: 'center' }) });
const onTravel = { follows: '' };

/** Everything a part paints with, so that a style switched to another keeps nothing of the last. */
function paint(colour, {
  opacity = 1, activeOpacity = null, radius = 0, percent = false, border = null, gradient = null,
  grow = [0, 0], touch = 'always', onlyBipolar = false,
} = {}) {
  return {
    visible: true,
    shape: 'rect',
    pattern: 'solid',
    motion: 'none',
    opacity,
    activeOpacity,
    growAlong: grow[0],
    growAcross: grow[1],
    cornerUnit: percent ? 'percent' : 'px',
    touch,
    onlyBipolar,
    'Background.Fill.colour': colour,
    'Background.Fill.gradientEnabled': !!gradient,
    ...(gradient ? { 'Background.Fill.gradient': gradient, 'Background.Fill.gradientOpacity': 100 } : {}),
    'Background.Border.enabled': !!border,
    'Background.Border.colour': border?.colour ?? 'FF000000',
    'Background.Border.thickness': border?.width ?? 1,
    'Background.Corners.radius': r2(radius),
  };
}
const hidden = { visible: false };
const clear = '00000000';
const linear = (angle, stops) => ({ type: 'linear', angle, edge: 0, stops: stops.map(([color, position]) => ({ color, position })) });

// The flat wheel's shading across it, and the realistic wheel's gloss and its darkening at the ends.
// The angles are a horizontal ribbon's (180 runs top to bottom); an upright one turns them.
const FLAT_WHEEL = linear(180, [['8C000000', 0], ['24FFFFFF', 50], ['8C000000', 100]]);
const GLOSS = linear(180, [['9E000000', 0], ['0DFFFFFF', 13], ['61FFFFFF', 40], ['0FFFFFFF', 52], ['08FFFFFF', 72], ['A8000000', 100]]);
const ENDS = linear(90, [['99000000', 0], [clear, 18], [clear, 82], ['99000000', 100]]);

/** The notch a wheel shows at the value: twice the indicator size along, 1 px short of its sides. */
function notch(colour, size) {
  return { ...paint(colour, { opacity: 0.85, activeOpacity: 1, radius: size, grow: [0, -1] }), ...onValue(size * 2) };
}

/**
 * The family patch that draws a ribbon in `style` with its own parts. `indicatorSize` is the Ribbon
 * section's (px), `colours` the five it paints with (RIBBON_ROLE_COLOURS by default). Every part is
 * written, on or off.
 */
export function ribbonStyleFamily(style, { indicatorSize = 3, colours = {} } = {}) {
  const c = { ...RIBBON_ROLE_COLOURS, ...Object.fromEntries(Object.entries(colours).filter(([, v]) => String(v ?? '').trim())) };
  const size = Math.max(1, Number(indicatorSize) || 3);
  const kind = String(style ?? '');
  if (kind === 'wheel3d') {
    return {
      component: {},
      parts: {
        bezel: { ...paint('8C000000', { radius: 28, percent: true, grow: [2, 2] }), ...onTravel, ...whole },
        body: { ...paint(c.wheel, { radius: 28, percent: true, gradient: GLOSS }), ...onTravel, ...whole },
        ridges: {
          ...paint('FF000000', { opacity: 0.58, activeOpacity: 0.26, radius: 28, percent: true }), ...onTravel, ...whole,
          pattern: 'ridges', patternCount: 0, edgeOpacity: 0.16, activeColour: 'FFFFFFFF', activeEdgeOpacity: 0.04,
        },
        shade: { ...paint(clear, { radius: 28, percent: true, gradient: ENDS }), ...onTravel, ...whole },
        centre: { ...paint('73FFFFFF', { grow: [0, 1], onlyBipolar: true }), ...onTravel, ...layout({ x: 50, width: 1.25, widthUnit: 'px', anchorX: 'center' }) },
        fill: hidden,
        // The ring that lights while it is touched, over the notch, as the drawing put it.
        glow: { ...paint(clear, { radius: 28, percent: true, grow: [-0.5, -0.5], border: { colour: c.glow, width: 2 }, touch: 'only' }), ...onTravel, ...whole, zIndex: 9 },
        indicator: notch(c.indicator, size),
        rim: { ...paint(clear, { radius: 28, percent: true, grow: [-0.5, -0.5], border: { colour: '14FFFFFF', width: 1 }, touch: 'never' }), ...onTravel, ...whole },
      },
    };
  }
  if (kind === 'wheel') {
    return {
      component: {},
      parts: {
        bezel: hidden,
        body: { ...paint(c.wheel, { radius: 28, percent: true, gradient: FLAT_WHEEL }), ...onTravel, ...whole },
        ridges: hidden,
        shade: hidden,
        centre: { ...paint('33FFFFFF', { onlyBipolar: true }), ...onTravel, ...layout({ x: 50, width: 1, widthUnit: 'px', anchorX: 'center' }) },
        fill: hidden,
        glow: { ...paint(clear, { radius: 28, percent: true, border: { colour: c.glow, width: 2 }, touch: 'only' }), ...onTravel, ...whole, zIndex: 9 },
        indicator: notch(c.indicator, size),
        rim: hidden,
      },
    };
  }
  // The flat strip, the default: a groove, a fill from its start (or its middle when bipolar) to the
  // value, a band of glow while it is touched, and a line at the value.
  return {
    component: {},
    parts: {
      bezel: hidden,
      body: { ...paint(c.track, { radius: 18, percent: true }), ...onTravel, ...whole },
      ridges: hidden,
      shade: hidden,
      centre: hidden,
      fill: { ...paint(c.fill, { opacity: 0.8 }), ...onTravel, ...whole, motion: 'fill', fillFrom: 'origin' },
      // Under the line at the value.
      glow: { ...paint(c.glow, { opacity: 0.5, grow: [0, 1], touch: 'only' }), ...onValue(20), zIndex: 6 },
      indicator: { ...paint(c.indicator), ...onValue(size) },
      rim: hidden,
    },
  };
}

/** The patch Convert to Parts writes on `control`: its own style, indicator size and colours. */
export function ribbonAsPartsPatch(control) {
  const r = control?._children?.Ribbon ?? {};
  const family = ribbonStyleFamily(String(r.style ?? 'ribbon'), {
    indicatorSize: r.indicatorSize,
    colours: { track: r.trackColour, fill: r.fillColour, indicator: r.indicatorColour, glow: r.glowColour, wheel: r.wheelColour },
  });
  const patch = { ...family.component };
  for (const [part, values] of Object.entries(family.parts)) {
    for (const [path, value] of Object.entries(values)) patch[`Parts.${part}.${path}`] = value;
  }
  return patch;
}
