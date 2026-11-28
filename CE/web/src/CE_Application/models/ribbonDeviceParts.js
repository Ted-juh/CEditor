// ribbonDeviceParts.js — a ribbon's, a pitch wheel's and a mod wheel's own parts.
//
// The three drew a flat touch strip, a flat wheel or a realistic wheel in code
// (editor/RibbonRenderer.svelte), their look a style name and six colours on the Ribbon section. As
// the knob's, the button's, the meter's and the crossfader's did, they become the control's own parts
// (docs/design/changeable-control-sets.md, piece B), hidden until a set or the author turns them on,
// in the order they are drawn:
//
//   bezel      the slot a wheel sits in
//   body       the strip's groove, or the wheel's body, its shading across it a gradient over it
//   ridges     a realistic wheel's grip lines, which scroll as it turns
//   shade      a wheel's darkening towards its ends: a gradient along it
//   centre     the mark at the middle of a bipolar ribbon
//   fill       the strip's fill, from its start (or its middle, when bipolar) to the value
//   glow       what lights while it is touched: a band at the value, or a ring round a wheel
//   indicator  the line or notch at the value
//   rim        a realistic wheel's rim highlight
//
// A part is laid out along the travel as a crossfader's is (models/crossfaderDeviceParts.js): its
// Layout's x and width along the travel, from its start (value 0, the bottom of an upright ribbon,
// the left of a horizontal one), y and height across it from its centre line, each in % or px; a
// part that `follows` 'handle' is placed from the value. The travel is the control's box 8 px in, less
// room for the old caption and readout while the ribbon still draws them (utils/ribbonLayout.js).
//
// What a ribbon needs beyond a crossfader's parts:
//
//   growAlong, growAcross   px the part reaches past its box at each end along and each side across
//                           (a bezel 2 px round the wheel; a notch 1 px short of the wheel's sides)
//   cornerUnit              'px' or 'percent': a corner in % of the part's shorter side, as a
//                           wheel's are, so it keeps its shape at any size
//   fillFrom 'origin'       a fill from the start, or from the middle when the ribbon is bipolar
//   onlyBipolar             drawn only while the ribbon is bipolar (the centre mark)
//   touch                   'always', 'only' (while it is touched and its glow is on) or 'never'
//                           (only while it is not); `activeOpacity` is its opacity while touched
//   pattern 'ridges'        lines across the part that scroll with the value round a cylinder,
//                           bunching towards the ends: `patternCount` of them (0: one per 6 px of
//                           travel, at least 6), each in the fill colour at `opacity` facing the
//                           viewer and `edgeOpacity` at the ends, with a highlight line 0.9 px further
//                           in `activeColour`, at `activeOpacity` and `activeEdgeOpacity`
//
// A gradient turns with the ribbon: its angle is the horizontal ribbon's, and an upright ribbon's is
// 90 degrees less, so a wheel's gloss runs across it either way.

export const RIBBON_DEVICE_TYPES = new Set(['Ribbon', 'PitchWheel', 'ModWheel']);
export const RIBBON_DEVICE_PARTS = ['bezel', 'body', 'ridges', 'shade', 'centre', 'fill', 'glow', 'indicator', 'rim'];
export const RIBBON_TOUCH = ['always', 'only', 'never'];
const PART_SET = new Set(RIBBON_DEVICE_PARTS);

/** The inset of the travel from the control's edges, in px: the renderer's and the drag's. */
export const RIBBON_PAD = 8;

function background(colour, radius = 0) {
  return {
    _type: 'Background',
    mode: 'solid',
    _children: {
      Fill: { _type: 'Fill', colour, gradientEnabled: false, gradient: null, gradientOpacity: 100, imageEnabled: false, overlayEnabled: false },
      Border: { _type: 'Border', enabled: false, colour: 'FF000000', thickness: 1 },
      Corners: { _type: 'Corners', radius },
    },
  };
}

const FILLS = {
  bezel: '8C000000', body: '{control.track}', ridges: 'FF000000', shade: '00000000',
  centre: '73FFFFFF', fill: '{control.fill}', glow: '{accent}', indicator: '{control.cap}', rim: '00000000',
};

function ribbonPart(name, zIndex) {
  const onValue = name === 'indicator' || name === 'glow';
  return {
    _type: 'Part',
    name,
    role: name,
    visible: false,
    opacity: name === 'fill' ? 0.8 : name === 'glow' ? 0.5 : 1,
    zIndex,
    acceptsStatePatches: true,
    clipChildren: false,
    shape: 'rect',
    shapeDepth: 20,
    shapePath: '',
    pattern: name === 'ridges' ? 'ridges' : 'solid',
    patternCount: name === 'ridges' ? 0 : 4,
    patternRows: 3,
    cellWidth: null,
    cellHeight: null,
    follows: onValue ? 'handle' : '',
    motion: name === 'fill' ? 'fill' : 'none',
    fillFrom: name === 'fill' ? 'origin' : 'start',
    source: 'mix',
    growAlong: 0,
    growAcross: 0,
    cornerUnit: 'px',
    onlyBipolar: name === 'centre',
    touch: name === 'glow' ? 'only' : 'always',
    activeOpacity: null,
    edgeOpacity: null,
    activeColour: name === 'ridges' ? 'FFFFFFFF' : '',
    activeEdgeOpacity: null,
    shadowOffsetX: 0,
    shadowOffset: 0,
    shadowBlur: 0,
    shadowColour: '',
    _children: {
      Layout: {
        _type: 'PartLayout',
        mode: 'absolute',
        x: onValue ? 0 : name === 'centre' ? 50 : 0,
        y: 0,
        width: onValue ? 3 : name === 'centre' ? 1.25 : 100,
        height: 100,
        xUnit: onValue ? 'px' : 'percent',
        yUnit: 'px',
        widthUnit: onValue || name === 'centre' ? 'px' : 'percent',
        heightUnit: 'percent',
        anchorX: onValue || name === 'centre' ? 'center' : 'left',
        anchorY: 'center',
        rotation: 0,
      },
      Background: background(FILLS[name]),
    },
  };
}

/** The nine parts, hidden: a ribbon that does not turn them on draws as it always did. */
export function createRibbonDeviceParts() {
  return {
    _type: 'Parts',
    _children: Object.fromEntries(RIBBON_DEVICE_PARTS.map((name, i) => [name, ribbonPart(name, i)])),
  };
}

export function isRibbonDevicePart(name) {
  return PART_SET.has(String(name));
}

/** Whether a ribbon is drawn with its parts: one of them is on. */
export function ribbonDeviceDrawn(control) {
  const core = control?._children?.Core ?? {};
  if (!RIBBON_DEVICE_TYPES.has(String(core.controlType ?? ''))) return false;
  const parts = control?._children?.Parts?._children ?? {};
  return RIBBON_DEVICE_PARTS.some((name) => parts[name]?.visible === true);
}
