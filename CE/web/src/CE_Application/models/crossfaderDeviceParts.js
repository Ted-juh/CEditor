// crossfaderDeviceParts.js — a crossfader's own parts.
//
// A crossfader drew its groove, its two fills, the centre detent, the gain bars and one of five
// handles in code (editor/CrossfaderRenderer.svelte), its look a handful of fields on the Crossfader
// section (handleStyle, trackSize, handleSize, showGains and five colours). As the knob's, the
// button's and the meter's did, it becomes the control's own parts (docs/design/
// changeable-control-sets.md, piece B), hidden until a set or the author turns them on, in the order
// they are drawn:
//
//   track    the groove the handle runs along
//   fillA    the A side's fill: from the A end to the handle
//   fillB    the B side's fill: from the handle to the B end
//   detent   the mark at the centre
//   gainA    a bar as long as the A side's gain under the curve law
//   gainB    the same for the B side
//   handle   the cap that slides with the mix
//   shine    a highlight on the handle
//   grip     a line or a dot on the handle
//
// Unlike a meter's, a crossfader's parts are not in a frame scaled to fit: a crossfader stretches to
// its box, and its handle and groove are sized in pixels, as a slider's are. So a part is laid out
// along the travel, the line the handle runs on between the control's inner edges (10 px in, as the
// drag reads it: utils/crossfaderLayout.js). Its Layout says, in the vocabulary every part uses:
//
//   x, width    along the travel: x from the A end (a part that `follows` the handle: from the
//               handle's centre), its length `width`; in % of the travel or in px
//   y, height   across it: y from the travel's centre line, positive below a horizontal crossfader
//               and to the right of an upright one, its thickness `height`; in % of the inner box's
//               width across, or in px
//   anchorX     the point of the part x places: its A-end edge ('left'), its middle, its B-end edge
//               ('right')
//   anchorY     the same across: 'top', 'center', 'bottom'
//
// An upright crossfader (Crossfader.orientation 'vertical') is the same parts turned, A at the
// foot: what lies below the line of a horizontal one lies to the right of an upright one. Shapes,
// gradients and shadows are drawn the right way up.
//
// `motion` says how a part answers the crossfader:
//
//   none   it does not (or it rides the handle: `follows` 'handle')
//   fill   it shows only part of its box, from its `fillFrom` end ('start', the A end, or 'end'): up
//          to the handle with `source` 'mix', or as far as a side's gain with 'gainA' or 'gainB'
//
// A part paints as a meter's does: a fill with a gradient over it, a border and a corner (px), a
// finish, and a drop shadow (`shadowOffsetX`, `shadowOffset` and `shadowBlur` in px, `shadowColour`).
// The A and B words are still the crossfader's own text, drawn as they were, between the parts below
// CROSSFADER_WORDS_Z and those above it.

export const CROSSFADER_DEVICE_TYPES = new Set(['Crossfader']);
export const CROSSFADER_DEVICE_PARTS = ['track', 'fillA', 'fillB', 'detent', 'gainA', 'gainB', 'handle', 'shine', 'grip'];
export const CROSSFADER_MOTIONS = ['none', 'fill'];
export const CROSSFADER_FILL_SOURCES = ['mix', 'gainA', 'gainB'];
const PART_SET = new Set(CROSSFADER_DEVICE_PARTS);
const RIDES_HANDLE = new Set(['handle', 'shine', 'grip']);

/**
 * Where the A and B words come in the drawing order: over the parts below this z-index (the groove,
 * the fills and the detent, as the factory orders them) and under the rest (the gain bars and the
 * handle), as the crossfader drew them.
 */
export const CROSSFADER_WORDS_Z = 3.5;

/** The inset of the travel from the control's edges, in px: the renderer's and the drag's. */
export const CROSSFADER_PAD = 10;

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

// Where each part sits until a set or the author says otherwise: the factory crossfader's own
// drawing (a 10 px groove, a 14 px handle), so a part turned on alone lands where it drew.
const LAYOUTS = {
  track: { x: 0, width: 100, widthUnit: 'percent', height: 10, anchorX: 'left' },
  fillA: { x: 0, width: 100, widthUnit: 'percent', height: 10, anchorX: 'left' },
  fillB: { x: 0, width: 100, widthUnit: 'percent', height: 10, anchorX: 'left' },
  detent: { x: 50, width: 1.5, widthUnit: 'px', height: 14, anchorX: 'center' },
  gainA: { x: 0, width: 50, widthUnit: 'percent', y: 50, yUnit: 'percent', height: 3, anchorX: 'left', anchorY: 'bottom' },
  gainB: { x: 100, width: 50, widthUnit: 'percent', y: 50, yUnit: 'percent', height: 3, anchorX: 'right', anchorY: 'bottom' },
  handle: { x: 0, xUnit: 'px', width: 9.52, widthUnit: 'px', height: 14, anchorX: 'center' },
  shine: { x: 0, xUnit: 'px', width: 5.52, widthUnit: 'px', y: -2.67, yUnit: 'px', height: 4.67, anchorX: 'center' },
  grip: { x: 0, xUnit: 'px', width: 4, widthUnit: 'px', height: 4, anchorX: 'center' },
};

const FILLS = {
  track: '{control.track}', fillA: '{control.fill}', fillB: '{control.range}', detent: '55FFFFFF',
  gainA: '{control.fill}', gainB: '{control.range}', handle: '{control.cap}', shine: 'FFFFFFFF', grip: '{control.fill}',
};

function crossfaderPart(name, zIndex) {
  const layout = LAYOUTS[name];
  const motion = name === 'fillA' || name === 'fillB' || name === 'gainA' || name === 'gainB' ? 'fill' : 'none';
  return {
    _type: 'Part',
    name,
    role: name,
    visible: false,
    opacity: name === 'fillA' || name === 'fillB' ? 0.85 : name === 'shine' ? 0.3 : 1,
    zIndex,
    acceptsStatePatches: true,
    clipChildren: false,
    shape: name === 'grip' ? 'ellipse' : 'rect',
    shapeDepth: 20,
    shapePath: '',
    pattern: 'solid',
    patternCount: 4,
    patternRows: 3,
    cellWidth: null,
    cellHeight: null,
    follows: RIDES_HANDLE.has(name) ? 'handle' : '',
    motion,
    fillFrom: name === 'fillB' || name === 'gainB' ? 'end' : 'start',
    source: name === 'gainA' ? 'gainA' : name === 'gainB' ? 'gainB' : 'mix',
    shadowOffsetX: 0,
    shadowOffset: 0,
    shadowBlur: 0,
    shadowColour: '',
    _children: {
      Layout: {
        _type: 'PartLayout',
        mode: 'absolute',
        x: layout.x,
        y: layout.y ?? 0,
        width: layout.width,
        height: layout.height,
        xUnit: layout.xUnit ?? 'percent',
        yUnit: layout.yUnit ?? 'px',
        widthUnit: layout.widthUnit,
        heightUnit: 'px',
        anchorX: layout.anchorX,
        anchorY: layout.anchorY ?? 'center',
        rotation: 0,
      },
      Background: background(FILLS[name], name === 'track' || name === 'fillA' || name === 'fillB' ? 5 : name === 'handle' ? 3 : 0),
    },
  };
}

/** The nine parts, hidden: a crossfader that does not turn them on draws as it always did. */
export function createCrossfaderDeviceParts() {
  return {
    _type: 'Parts',
    _children: Object.fromEntries(CROSSFADER_DEVICE_PARTS.map((name, i) => [name, crossfaderPart(name, i)])),
  };
}

export function isCrossfaderDevicePart(name) {
  return PART_SET.has(String(name));
}

/** Whether a crossfader is drawn with its parts: one of them is on. */
export function crossfaderDeviceDrawn(control) {
  const core = control?._children?.Core ?? {};
  if (!CROSSFADER_DEVICE_TYPES.has(String(core.controlType ?? ''))) return false;
  const parts = control?._children?.Parts?._children ?? {};
  return CROSSFADER_DEVICE_PARTS.some((name) => parts[name]?.visible === true);
}
