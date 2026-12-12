// staticPartBaking.test.js — folding unchanging parts into one SVG, and refusing to when unsure.
//
// A GAIA fader is 26 parts and 22 of them are printed scale marks that never move. Across that
// panel, 2,821 of 3,295 parts can never change, and every one is a DOM element the browser has to
// create, style, lay out and paint. Compiling them to a single SVG takes the surface from 12,025
// nodes to 5,584, load script from 2,295 ms to 1,800 ms and heap from 333 MB to 150 MB.
//
// The risk is not that the SVG looks slightly wrong. It is that a part which CAN move gets baked
// and freezes — a knob whose pointer never turns, which reads as a broken binding and is nowhere
// near the binding code. So almost everything here is about REFUSING, and each refusal is asserted
// by name rather than in bulk: a test that only checks "some things are refused" passes just as
// happily when the reason changes underneath it.
//
// The other half is the creator. Baking is a canvas concern; authoring must always see real,
// separate layers. That holds today because the design surface renders parts directly instead of
// through CanvasControl — true by construction, load-bearing, and therefore pinned below.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { createPartNode } from '../src/CE_Application/utils/customComponentFactory.js';
import { isBakeable, partsToSvg, svgToDataUrl, whyNotBakeable } from '../src/CE_Application/utils/partsToSvg.js';
import {
  BAKED_PART_NAME, bakeStaticPartEntries, classifyParts, clearBakeCache, bakeCacheSize,
  movingPartNames, whyControlNotBakeable, bakeCacheStats,
} from '../src/CE_Application/utils/staticPartBaking.js';

const SRC = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../src/CE_Application');
const clone = (value) => JSON.parse(JSON.stringify(value));

/** A plain filled rectangle part — the case the whole optimisation exists for. */
function plainPart(name, overrides = {}) {
  const part = createPartNode(name, {
    layout: { x: 1, y: 2, width: 10, height: 20, xUnit: 'px', yUnit: 'px', anchorX: 'left', anchorY: 'top' },
    sections: { Background: clone(SECTION_DEFAULTS.Background) },
  });
  part._children.Background._children.Fill.colour = 'FF102030';
  part._children.Background._children.Border.enabled = false;
  Object.assign(part, overrides);
  return part;
}

function componentWith(parts, extra = {}) {
  const control = createControl('CustomComponent', { Core: { id: 'cc' }, Transform: { width: 40, height: 40 } });
  control._children.Parts = { _type: 'Parts', _children: parts };
  Object.assign(control._children, extra);
  return control;
}

const entriesOf = (control) => Object.entries(control._children.Parts._children);

test('a non-first part edit invalidates the image; MIDI-only edits and undo reuse it', () => {
  clearBakeCache();
  const control = componentWith(Object.fromEntries(['a', 'b', 'c', 'd'].map(n => [n, plainPart(n)])));
  const bake = c => bakeStaticPartEntries(c, entriesOf(c), 40, 40)[0][1]._children.Background._children.Fill.imageSrc;
  const original = bake(control);
  const changed = { ...control, _children: { ...control._children,
    Parts: { _children: { ...control._children.Parts._children, d: plainPart('d', { opacity: 0.25 }) } } } };
  assert.notEqual(bake(changed), original, 'the first part is unchanged, but the picture is different');
  assert.equal(bakeCacheStats().builds, 2);
  const midiOnly = clone(control);
  midiOnly._children.DeviceBindings = { bindings: [{ parameterId: 'new.cc', deviceRole: 'synth' }] };
  assert.equal(bake(midiOnly), original);
  assert.equal(bakeCacheStats().builds, 2, 'equal older artwork is reused after undo or nonvisual edits');
  clearBakeCache();
  assert.equal(bake(control), original);
  assert.equal(bakeCacheStats().builds, 1, 'clearing must clear the identity cache as well');
});

test('turning solid fill off cannot return the solid image from the content cache', () => {
  clearBakeCache();
  const control = componentWith(Object.fromEntries(['a', 'b', 'c', 'd'].map(n => [n, plainPart(n)])));
  const original = bakeStaticPartEntries(control, entriesOf(control), 40, 40);
  const changed = clone(control);
  changed._children.Parts._children.d._children.Background._children.Fill.solidEnabled = false;
  const next = bakeStaticPartEntries(changed, entriesOf(changed), 40, 40);
  assert.notEqual(next[0][1]._children.Background._children.Fill.imageSrc,
    original[0][1]._children.Background._children.Fill.imageSrc);
});

/* ------------------------------------------------------------------ what it will draw */

test('a plain rectangle bakes, and its geometry survives', () => {
  const svg = partsToSvg([['a', plainPart('a')]], 40, 40);
  assert.match(svg, /<rect x="1" y="2" width="10" height="20"/);
  assert.match(svg, /fill="#102030"/);
  assert.match(svg, /viewBox="0 0 40 40"/);
});

test('a rotated part turns about its pivot, not its own middle', () => {
  // The knob pointer, in SVG form. It sits in the top half and must swing about the KNOB's centre,
  // which is below its own box — so pivotY is over 100%. Getting this wrong in CSS made every
  // pointer aim up-and-left instead of down-and-left; there is no reason the SVG path should be
  // allowed to reintroduce it.
  const part = plainPart('pointer');
  Object.assign(part._children.Layout, { x: 10, y: 4, width: 4, height: 12, rotation: -135, pivotX: 50, pivotY: 200 });
  const svg = partsToSvg([['pointer', part], ['b', plainPart('b')]], 40, 40);
  // centre = x + width*0.5 = 12, y + height*2 = 28
  assert.match(svg, /rotate\(-135 12\.000 28\.000\)/);
});

const gradientPart = (gradient, layout = {}) => {
  const part = plainPart('rim');
  Object.assign(part._children.Layout, layout);
  Object.assign(part._children.Background._children.Fill, { gradientEnabled: true, gradient });
  return part;
};
const twoStops = [{ color: '8A949E', position: 0 }, { color: '171B1F', position: 100 }];

test('a linear gradient keeps its angle and every stop', () => {
  const svg = partsToSvg([['rim', gradientPart({ type: 'linear', angle: 180, stops: twoStops })], ['b', plainPart('b')]], 40, 40);
  // The part is 10 x 20 at (1, 2): 180deg runs down its middle, top edge to bottom edge.
  assert.match(svg, /<linearGradient id="g0" gradientUnits="userSpaceOnUse" x1="6\.000" y1="2\.000" x2="6\.000" y2="22\.000">/, '180deg should run top to bottom');
  assert.match(svg, /stop-color="#8A949E"/);
  assert.match(svg, /stop-color="#171B1F"/);
  assert.match(svg, /fill="url\(#g0\)"/);
});

test('a gradient is laid out as CSS lays it out, at any angle and on any box', () => {
  // CSS: a line through the centre at the angle, |w sin a| + |h cos a| long, so the first and last
  // colours land exactly in the corners. In percent of the shape, which this used to emit, a 45deg
  // gradient on a square stopped short of the corners and on any other box was not at 45deg.
  const ends = (gradient, layout) => {
    const svg = partsToSvg([['rim', gradientPart(gradient, layout)]], 200, 200);
    return /x1="([-\d.]+)" y1="([-\d.]+)" x2="([-\d.]+)" y2="([-\d.]+)"/.exec(svg).slice(1).map(Number);
  };
  const square = { x: 0, y: 0, width: 100, height: 100 };
  assert.deepEqual(ends({ type: 'linear', angle: 45, stops: twoStops }, square), [0, 100, 100, 0], '45deg on a square: corner to corner');
  assert.deepEqual(ends({ type: 'linear', angle: 90, stops: twoStops }, square), [0, 50, 100, 50], '90deg: left to right');
  assert.deepEqual(ends({ type: 'linear', stops: twoStops }, square), [0, 50, 100, 50], 'no angle is 90deg, as gradientCSS reads it');
  // 100 x 20 at 45deg: the line is still at 45deg, and (100 + 20) * sin 45 long.
  const [x1, y1, x2, y2] = ends({ type: 'linear', angle: 45, stops: twoStops }, { x: 0, y: 0, width: 100, height: 20 });
  assert.ok(Math.abs((x2 - x1) - (y1 - y2)) < 0.01, 'still at 45 degrees on a box that is not square');
  assert.ok(Math.abs(Math.hypot(x2 - x1, y2 - y1) - 120 * Math.SQRT1_2) < 0.01, 'as long as CSS makes it');
});

test('a radial gradient is an ellipse in percent of the box, and stops are sorted', () => {
  const svg = partsToSvg([['rim', gradientPart({ type: 'radial', centerX: 25, centerY: 50, radiusX: 30, radiusY: 70,
    stops: [{ color: '171B1F', position: 100 }, { color: 'FF8A949E', position: 0 }] }, { x: 10, y: 20, width: 100, height: 50 })]], 200, 200);
  assert.match(svg, /<radialGradient id="g0" gradientUnits="userSpaceOnUse" cx="0" cy="0" r="1" gradientTransform="translate\(35\.000 45\.000\) scale\(30\.000 35\.000\)">/);
  assert.match(svg, /<stop offset="0%" stop-color="#8A949E"\/><stop offset="100%" stop-color="#171B1F"\/>/, 'CSS sorts stops; AARRGGBB is read as the panel writes it');
});

test('solid and gradient both on are both drawn, the gradient over the solid', () => {
  const svg = partsToSvg([['rim', gradientPart({ type: 'linear', angle: 180, stops: twoStops })]], 40, 40);
  assert.match(svg, /<rect [^>]*fill="#102030"[^>]*\/><rect [^>]*fill="url\(#g0\)"\/>/);
  const alone = gradientPart({ type: 'linear', angle: 180, stops: twoStops });
  alone._children.Background._children.Fill.solidEnabled = false;
  assert.equal((partsToSvg([['rim', alone]], 40, 40).match(/<rect/g) ?? []).length, 1);
});

test('a solid layer with no colour paints nothing, as the renderer paints nothing', () => {
  const part = plainPart('a');
  delete part._children.Background._children.Fill.colour;
  assert.equal(partsToSvg([['a', part]], 40, 40), null);
});

test('a faded, bordered part fades as one picture', () => {
  // Opacity multiplied into the fill and the stroke separately let the fill show through the
  // border; CSS fades the part as a whole.
  const part = plainPart('a', { opacity: 0.5 });
  Object.assign(part._children.Background._children.Border, { enabled: true, linked: true, style: 'solid', thickness: 2, colour: 'FFFFFFFF' });
  const svg = partsToSvg([['a', part]], 40, 40);
  assert.match(svg, /<g opacity="0\.500"><rect [^>]*fill-opacity="1\.000"\/><rect [^>]*stroke-opacity="1\.000"[^>]*\/><\/g>/);
  // Alone, the one rect carries it.
  assert.match(partsToSvg([['a', plainPart('a', { opacity: 0.5 })]], 40, 40), /<rect [^>]*fill-opacity="1\.000" opacity="0\.500"\/>/);
});

/* ------------------------------------------------------------------ the shapes that are not boxes */

const shaped = (kind, layout = {}, meta) => {
  const part = plainPart(kind, { kind, ...(meta ? { meta } : {}) });
  Object.assign(part._children.Layout, { x: 5, y: 6, width: 20, height: 10, ...layout });
  return part;
};
const bordered = (part, thickness = 2, colour = 'FFFF0000') => {
  Object.assign(part._children.Background._children.Border, { enabled: true, linked: true, style: 'solid', thickness, colour });
  return part;
};

test('a circle, a ring and a capsule are the box at its roundest', () => {
  for (const kind of ['circle', 'ring', 'capsule']) {
    assert.equal(whyNotBakeable(shaped(kind)), null, kind);
    assert.match(partsToSvg([['a', shaped(kind)]], 40, 40), /<rect x="5" y="6" width="20" height="10" rx="5" ry="5" fill="#102030"/, kind);
  }
  // The border is inside the shape, and its centreline is half its thickness in.
  const svg = partsToSvg([['a', bordered(shaped('circle', { width: 20, height: 20 }), 2)]], 40, 40);
  assert.match(svg, /<rect x="6" y="7" width="18" height="18" rx="9" ry="9" fill="none" stroke="#FF0000" stroke-opacity="1\.000" stroke-width="2"\/>/);
  assert.equal(whyNotBakeable(bordered(shaped('circle', { width: 20, height: 20 }), 11)), 'border thicker than the shape');
});

test('a round shape\'s gradient is inside its border, where the live layer is', () => {
  const part = bordered(shaped('circle', { width: 20, height: 20 }), 2);
  Object.assign(part._children.Background._children.Fill, { gradientEnabled: true, gradient: { type: 'linear', angle: 180, stops: twoStops } });
  const svg = partsToSvg([['a', part]], 40, 40);
  assert.match(svg, /<rect x="7" y="8" width="16" height="16" rx="8" ry="8" fill="url\(#g0\)"\/>/);
  assert.match(svg, /<linearGradient id="g0" gradientUnits="userSpaceOnUse" x1="15\.000" y1="8\.000" x2="15\.000" y2="24\.000">/);
});

test('a polygon is its points in its own box, the stroke kept inside', () => {
  assert.equal(whyNotBakeable(shaped('triangle')), null);
  assert.match(partsToSvg([['a', shaped('triangle')]], 40, 40),
    /<g transform="translate\(5 6\)"><polygon points="10\.00,0\.00 20\.00,10\.00 0\.00,10\.00" fill="#102030" fill-opacity="1\.000"\/><\/g>/);
  // A 2px border: the points are drawn in a box inset by 1, as polygonToSvgPoints insets them live.
  assert.match(partsToSvg([['a', bordered(shaped('triangle'))]], 40, 40),
    /<polygon points="10\.00,1\.00 19\.00,9\.00 1\.00,9\.00" fill="#102030" fill-opacity="1\.000" stroke="#FF0000" stroke-opacity="1\.000" stroke-width="2" stroke-linejoin="round"\/>/);
  for (const kind of ['rightTriangle', 'parallelogram', 'trapezoid', 'diamond', 'pentagon', 'hexagon', 'star', 'chevron', 'arrow', 'plus']) {
    assert.equal(whyNotBakeable(shaped(kind)), null, kind);
  }
});

test('a polygon with a gradient: solid, gradient on the part\'s box, then the stroke alone', () => {
  const part = bordered(shaped('diamond'));
  Object.assign(part._children.Background._children.Fill, { gradientEnabled: true, gradient: { type: 'linear', angle: 90, stops: twoStops } });
  const svg = partsToSvg([['a', part]], 40, 40);
  assert.match(svg, /<polygon [^>]*fill="#102030" fill-opacity="1\.000"\/><polygon [^>]*fill="url\(#g0\)"\/><polygon [^>]*fill="none" stroke="#FF0000"/);
  // The gradient spans the PART's box (20 wide), not the inset polygon's.
  assert.match(svg, /x1="0\.000" y1="5\.000" x2="20\.000" y2="5\.000"/);
});

test('a turned shape turns about its pivot in its own box, and fades as one', () => {
  const part = shaped('triangle', { rotation: 30, pivotX: 0, pivotY: 100 });
  part.opacity = 0.25;
  assert.match(partsToSvg([['a', part]], 40, 40), /<g opacity="0\.250" transform="translate\(5 6\) rotate\(30 0\.000 10\.000\)">/);
});

test('a line is a stroke across its middle, with the renderer\'s fallbacks', () => {
  assert.equal(whyNotBakeable(shaped('line')), null);
  // No border: the fill's colour, 2 wide.
  assert.match(partsToSvg([['a', shaped('line')]], 40, 40),
    /<line x1="0" y1="5" x2="20" y2="5" stroke="#102030" stroke-opacity="1\.000" stroke-width="2" stroke-linecap="round"\/>/);
  // A border: its colour and thickness.
  assert.match(partsToSvg([['a', bordered(shaped('line'), 3)]], 40, 40), /stroke="#FF0000" stroke-opacity="1\.000" stroke-width="3"/);
  // Neither: white.
  const bare = shaped('line');
  bare._children.Background._children.Fill.solidEnabled = false;
  assert.match(partsToSvg([['a', bare]], 40, 40), /stroke="#FFFFFF"/);
});

test('a Pen path: closed a polygon, open a stroke', () => {
  const points = [[0, 0], [1, 0], [0.5, 1]];
  const closed = shaped('path', {}, { vectorPoints: points, closed: true });
  assert.equal(whyNotBakeable(closed), null);
  assert.match(partsToSvg([['a', closed]], 40, 40), /<polygon points="0\.00,0\.00 20\.00,0\.00 10\.00,10\.00" fill="#102030"/);
  const open = shaped('path', {}, { vectorPoints: points, closed: false });
  assert.equal(whyNotBakeable(open), null);
  assert.match(partsToSvg([['a', open]], 40, 40),
    /<polyline points="1\.00,1\.00 19\.00,1\.00 10\.00,9\.00" fill="none" stroke="#102030" stroke-opacity="1\.000" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"\/>/);
  assert.equal(whyNotBakeable(shaped('path')), 'a path with no points');
});

test('a compound path, what the artwork importers make of every shape, is a filled outline', () => {
  // Path data in 0..1 of the box, a hole in it: scaled into the box and filled by the even-odd rule.
  const pathData = 'M 0 0 L 1 0 L 1 1 L 0 1 Z M 0.25 0.25 L 0.75 0.25 L 0.75 0.75 L 0.25 0.75 Z';
  const part = shaped('path', {}, { pathData, closed: true });
  assert.equal(whyNotBakeable(part), null);
  assert.match(partsToSvg([['a', part]], 40, 40),
    /<g transform="translate\(5 6\)"><path d="M 0 0 L 20 0 L 20 10 L 0 10 Z M 5 2\.5 L 15 2\.5 L 15 7\.5 L 5 7\.5 Z" fill-rule="evenodd" fill="#102030" fill-opacity="1\.000"\/><\/g>/);
  // Its border is bands along the outline, each an inset worked out elsewhere: left live.
  assert.equal(whyNotBakeable(bordered(shaped('path', {}, { pathData, closed: true }))), 'border along an outline');
  // Turned under a fixed light, the outline turns and the fill does not.
  assert.equal(whyNotBakeable(shaped('path', { rotation: 20 }, { pathData, closed: true, fixedLight: true })), 'a fixed light on a turned outline');
});

test('an open compound path is a stroke, scaled into the box less half its width, the stroke not scaled', () => {
  const part = shaped('path', {}, { pathData: 'M 0 0 C 0.5 0 0.5 1 1 1', closed: false });
  assert.equal(whyNotBakeable(part), null);
  assert.match(partsToSvg([['a', part]], 40, 40),
    /<path d="M 0 0 C 0\.5 0 0\.5 1 1 1" transform="translate\(1 1\) scale\(18 8\)" fill="none" stroke="#102030" stroke-opacity="1\.000" stroke-width="2" stroke-linejoin="round" stroke-linecap="round" vector-effect="non-scaling-stroke"\/>/);
});

test('the data URL is base64, not percent-encoded', () => {
  // Not a style choice. The document references its own gradients as url(#g0), and
  // encodeURIComponent leaves parentheses alone — so the inner ")" closes the CSS url(...) early
  // and the browser silently fails to decode. It cost a screenshot with every knob body missing.
  const part = plainPart('rim');
  Object.assign(part._children.Background._children.Fill, {
    gradientEnabled: true,
    gradient: { type: 'linear', angle: 0, stops: [{ color: 'FFFFFF', position: 0 }, { color: '000000', position: 100 }] },
  });
  const url = svgToDataUrl(partsToSvg([['rim', part], ['b', plainPart('b')]], 40, 40));
  assert.match(url, /^data:image\/svg\+xml;base64,/);
  assert.ok(!url.includes(')'), 'a bare ")" in a data URL truncates it inside CSS url(...)');
});

/* ------------------------------------------------------------------ what it refuses, by name */

test('every construct the serializer does not fully understand is refused by name', () => {
  const cases = [
    ["text part (an <img> cannot see the page's fonts)", () => createPartNode('t', { sections: { Text: clone(SECTION_DEFAULTS.Text) } })],
    ['part kind "arctrack"', () => plainPart('c', { kind: 'arcTrack' })],
    ['part kind "boolean"', () => plainPart('g', { kind: 'boolean' })],
    ['renderer "valueArc"', () => plainPart('rn', { meta: { renderer: 'valueArc' } })],
    ['arc meta', () => plainPart('ra', { meta: { ringArc: {} } })],
    ['an icon', () => { const p = plainPart('ic'); p._children.Icon = { _type: 'Icon', source: 'library', id: 'x' }; return p; }],
    ['a picture', () => { const p = plainPart('im'); p._children.Image = { _type: 'Image', source: 'data:image/png;base64,AAAA' }; return p; }],
    ['a knob or slider carried as a part', () => plainPart('sl', { meta: { sliderControl: { control: {} } } })],
    ["casts a control's shadows", () => plainPart('se', { meta: { surfaceEffects: true } })],
    ['an operand of a combined shape', () => plainPart('op', { meta: { booleanGroup: 'plate' } })],
    ['orbits its pivot', () => { const p = plainPart('or', { meta: { orbit: true } }); p._children.Layout.rotation = 40; return p; }],
    ['background effects', () => { const p = plainPart('be'); p._children.Background._children.Effects = { _type: 'Effects', _children: { Bevel: { enabled: true } } }; return p; }],
    ['fill layer order', () => { const p = plainPart('lo'); Object.assign(p._children.Background._children.Fill, { layerOrder: ['gradient', 'solid', 'image', 'overlay'], gradientEnabled: true, gradient: { type: 'linear', stops: twoStops } }); return p; }],
    ['fill layer order', () => { const p = plainPart('lm'); p._children.Background._children.Fill.layerOrder = ['gradient']; return p; }],
    ['solid clip mode "border-inner"', () => { const p = plainPart('cm'); p._children.Background._children.Fill.solidClipMode = 'border-inner'; return p; }],
    ['gradient opacity', () => { const p = gradientPart({ type: 'linear', stops: twoStops }); p._children.Background._children.Fill.gradientOpacity = 50; return p; }],
    ['gradient type "conical"', () => gradientPart({ type: 'conical', stops: twoStops })],
    ['gradient edge hardness', () => gradientPart({ type: 'linear', edge: 40, stops: twoStops })],
    ['gradient with fewer than two stops', () => gradientPart({ type: 'linear', stops: [twoStops[0]] })],
    ['gradient stop outside 0 to 100', () => gradientPart({ type: 'linear', stops: [twoStops[0], { color: '000000', position: 140 }] })],
    ['translucent gradient stop', () => gradientPart({ type: 'linear', stops: [twoStops[0], { color: '80000000', position: 100 }] })],
    ['radial gradient with no radius', () => gradientPart({ type: 'radial', radiusX: 0, radiusY: 50, stops: twoStops })],
    ['effects section', () => { const p = plainPart('e'); p._children.Effects = clone(SECTION_DEFAULTS.Effects); return p; }],
    ['arc meta', () => plainPart('a', { meta: { valueArc: { colour: 'FF0000FF' } } })],
    ['clips children', () => plainPart('v', { clipChildren: true })],
    ['image or overlay fill', () => { const p = plainPart('i'); p._children.Background._children.Fill.imageEnabled = true; return p; }],
    ['solid blend mode "multiply"', () => { const p = plainPart('b'); p._children.Background._children.Fill.solidBlend = 'multiply'; return p; }],
    ['per-side border', () => { const p = plainPart('s'); Object.assign(p._children.Background._children.Border, { enabled: true, linked: false }); return p; }],
    ['border style "dashed"', () => { const p = plainPart('d'); Object.assign(p._children.Background._children.Border, { enabled: true, linked: true, style: 'dashed' }); return p; }],
    ['per-corner radii', () => { const p = plainPart('r'); Object.assign(p._children.Background._children.Corners, { radius: 4, linked: false }); return p; }],
    ['corner style "chamfer"', () => { const p = plainPart('ch'); Object.assign(p._children.Background._children.Corners, { radius: 4, style: 'chamfer' }); return p; }],
    ['widthUnit is "percent"', () => { const p = plainPart('p'); p._children.Layout.widthUnit = 'percent'; return p; }],
    ['layout mode "fill"', () => { const p = plainPart('f'); p._children.Layout.mode = 'fill'; return p; }],
    ['non top-left anchor', () => { const p = plainPart('an'); p._children.Layout.anchorX = 'center'; return p; }],
  ];

  for (const [expected, build] of cases) {
    const why = whyNotBakeable(build());
    assert.equal(why, expected, `expected refusal "${expected}", got "${why}"`);
  }
});

test('a bakeable part is genuinely bakeable', () => {
  assert.equal(whyNotBakeable(plainPart('ok')), null);
  assert.ok(isBakeable(plainPart('ok')));
});

/* ------------------------------------------------------------------ what can move */

test('a part any binding targets is never baked', () => {
  const control = componentWith({ slot: plainPart('slot'), cap: plainPart('cap'), tick0: plainPart('tick0'), tick1: plainPart('tick1') });
  control._children.Bindings = { _type: 'Bindings', _children: {
    capY: { name: 'capY', enabled: true, source: 'channel.value.normalized', target: 'Parts.cap.Layout.y' },
  } };

  assert.deepEqual([...movingPartNames(control)], ['cap']);
  const { bakeable, live } = classifyParts(control);
  assert.ok(!bakeable.includes('cap'), 'the part a binding moves was baked — it would be frozen');
  assert.deepEqual(live, ['cap']);
});

test('a control that can move its parts by any other route keeps all of them', () => {
  // Blunt on purpose. States, animations, generators and scripts are each a way for a part to
  // change, and a control with any of them is left entirely alone rather than reasoned about.
  // Narrowing this is allowed; narrowing it without a test that proves the narrowing is not.
  const parts = () => ({ a: plainPart('a'), b: plainPart('b'), c: plainPart('c'), d: plainPart('d') });
  const cases = [
    ['has states', { States: { _type: 'States', _children: { hover: { patches: {} } } } }],
    ['has animations', { Animations: { _type: 'Animations', _children: { spin: { target: 'Parts.a' } } } }],
    ['has generators', { Generators: { _type: 'Generators', _children: { ring: { count: 8 } } } }],
    ['a script addresses parts by name', { Scripts: { _type: 'Scripts', source: 'set("Parts.a.Layout.x", 4); // plenty long enough' } }],
    ['arpeggiator surface materializes its own parts', { Designer: { arpeggiator: { enabled: true } } }],
  ];
  for (const [expected, extra] of cases) {
    const control = componentWith(parts(), extra);
    assert.equal(whyControlNotBakeable(control), expected);
    assert.deepEqual(classifyParts(control).bakeable, [], `${expected}: parts were baked anyway`);
  }
});

test('a native control is never touched', () => {
  const knob = createControl('Knob', { Core: { id: 'k' } });
  assert.equal(whyControlNotBakeable(knob), 'not a custom component');
  const entries = Object.entries(knob._children.Parts?._children ?? {});
  if (entries.length) assert.equal(bakeStaticPartEntries(knob, entries, 60, 60), entries);
});

/* ------------------------------------------------------------------ the fold itself */

test('the static parts become one entry and the live ones stay', () => {
  const control = componentWith({
    tick0: plainPart('tick0'), tick1: plainPart('tick1'), tick2: plainPart('tick2'),
    body: plainPart('body'), cap: plainPart('cap'),
  });
  control._children.Bindings = { _type: 'Bindings', _children: {
    capY: { name: 'capY', enabled: true, target: 'Parts.cap.Layout.y' },
  } };

  const before = entriesOf(control);
  const after = bakeStaticPartEntries(control, before, 40, 40);
  assert.equal(after.length, 2, 'expected one baked entry plus the live cap');
  assert.equal(after[0][0], BAKED_PART_NAME);
  assert.equal(after[1][0], 'cap');
  assert.match(after[0][1]._children.Background._children.Fill.imageSrc, /^data:image\/svg\+xml;base64,/);
});

test('the baked part never goes behind the control', () => {
  // zIndex -1 puts it behind the content wrapper and it vanishes — found by screenshot, twice,
  // and invisible to every test that only checks the markup was produced.
  const control = componentWith({ a: plainPart('a'), b: plainPart('b'), c: plainPart('c'), d: plainPart('d') });
  const baked = bakeStaticPartEntries(control, entriesOf(control), 40, 40)[0][1];
  assert.ok(baked.zIndex >= 0, `baked part sits at z-index ${baked.zIndex} and would not be visible`);
});

test('when it cannot help, the entries come back untouched', () => {
  // What makes this safe to call unconditionally: no caller has to know the rules.
  const tiny = componentWith({ a: plainPart('a'), b: plainPart('b') });
  const entries = entriesOf(tiny);
  assert.equal(bakeStaticPartEntries(tiny, entries, 40, 40), entries, 'too few parts to be worth folding');

  const textOnly = componentWith(Object.fromEntries(['a', 'b', 'c', 'd'].map((n) => [n, createPartNode(n, { sections: { Text: clone(SECTION_DEFAULTS.Text) } })])));
  const textEntries = entriesOf(textOnly);
  assert.equal(bakeStaticPartEntries(textOnly, textEntries, 40, 40), textEntries, 'nothing bakeable, so nothing should change');
});

test('the cache folds identical looks onto one image', () => {
  // The 69 faders. They are 69 distinct objects holding the same drawing; without content-keying
  // the browser would decode 69 identical images.
  clearBakeCache();
  const make = () => componentWith({ a: plainPart('a'), b: plainPart('b'), c: plainPart('c'), d: plainPart('d') });
  const first = bakeStaticPartEntries(make(), entriesOf(make()), 40, 40)[0][1];
  const second = bakeStaticPartEntries(make(), entriesOf(make()), 40, 40)[0][1];
  assert.equal(bakeCacheSize(), 1, 'two identical looks produced two cache entries');
  assert.equal(first._children.Background._children.Fill.imageSrc, second._children.Background._children.Fill.imageSrc);
});

test('a changed part misses the cache', () => {
  // The invalidation story, and the reason the image is derived rather than stored: there is
  // nothing to invalidate, because the content IS the key.
  clearBakeCache();
  const control = componentWith({ a: plainPart('a'), b: plainPart('b'), c: plainPart('c'), d: plainPart('d') });
  const before = bakeStaticPartEntries(control, entriesOf(control), 40, 40)[0][1]._children.Background._children.Fill.imageSrc;

  const changed = componentWith({ a: plainPart('a'), b: plainPart('b'), c: plainPart('c'), d: plainPart('d') });
  changed._children.Parts._children.a._children.Background._children.Fill.colour = 'FFAA0000';
  const after = bakeStaticPartEntries(changed, entriesOf(changed), 40, 40)[0][1]._children.Background._children.Fill.imageSrc;

  assert.notEqual(after, before, 'a changed fill colour reused the old image');
  assert.equal(bakeCacheSize(), 2);
});

test('the digest covers every field the serializer reads', () => {
  // A collision draws the WRONG picture, silently. Each field the serializer consults is varied on
  // its own and must produce a different image; a field added to partsToSvg and forgotten in
  // digestOf fails right here.
  clearBakeCache();
  // Distinguishable, and overlapping: four identical rects at one position draw the same picture
  // whatever order they are in, so a z-index change would legitimately produce the same image and
  // the test would be measuring nothing.
  const base = () => {
    const parts = { a: plainPart('a'), b: plainPart('b'), c: plainPart('c'), d: plainPart('d') };
    ['FF112233', 'FF445566', 'FF778899', 'FFAABBCC'].forEach((colour, i) => {
      const part = parts[['a', 'b', 'c', 'd'][i]];
      part._children.Background._children.Fill.colour = colour;
      part.zIndex = i;
    });
    return parts;
  };
  const seen = new Set();
  const urlFor = (mutate) => {
    const parts = base();
    mutate(parts.a);
    const control = componentWith(parts);
    return bakeStaticPartEntries(control, entriesOf(control), 40, 40)[0][1]._children.Background._children.Fill.imageSrc;
  };

  const mutations = [
    ['baseline', () => {}],
    ['x', (p) => { p._children.Layout.x = 7; }],
    ['y', (p) => { p._children.Layout.y = 7; }],
    ['width', (p) => { p._children.Layout.width = 7; }],
    ['height', (p) => { p._children.Layout.height = 7; }],
    ['rotation', (p) => { p._children.Layout.rotation = 30; }],
    ['pivotX', (p) => { p._children.Layout.rotation = 30; p._children.Layout.pivotX = 10; }],
    ['pivotY', (p) => { p._children.Layout.rotation = 30; p._children.Layout.pivotY = 10; }],
    ['fill colour', (p) => { p._children.Background._children.Fill.colour = 'FF00FF00'; }],
    ['corner radius', (p) => { p._children.Background._children.Corners.radius = 3; }],
    ['border on', (p) => { Object.assign(p._children.Background._children.Border, { enabled: true, thickness: 1, colour: 'FF00FFFF' }); }],
    ['opacity', (p) => { p.opacity = 0.4; }],
    ['kind', (p) => { p.kind = 'circle'; }],
    ['another kind', (p) => { p.kind = 'diamond'; }],
    ['path points', (p) => { p.kind = 'path'; p.meta = { vectorPoints: [[0, 0], [1, 0], [0.5, 1]], closed: true }; }],
    ['path points moved', (p) => { p.kind = 'path'; p.meta = { vectorPoints: [[0, 0], [1, 0], [0.2, 1]], closed: true }; }],
    ['path open', (p) => { p.kind = 'path'; p.meta = { vectorPoints: [[0, 0], [1, 0], [0.5, 1]], closed: false }; }],
    ['path data', (p) => { p.kind = 'path'; p.meta = { pathData: 'M 0 0 L 1 0 L 1 1 Z', closed: true }; }],
    ['path data changed', (p) => { p.kind = 'path'; p.meta = { pathData: 'M 0 0 L 1 0 L 0 1 Z', closed: true }; }],
    ['gradient', (p) => { Object.assign(p._children.Background._children.Fill, { gradientEnabled: true, gradient: { type: 'linear', angle: 45, stops: twoStops } }); }],
    ['gradient angle', (p) => { Object.assign(p._children.Background._children.Fill, { gradientEnabled: true, gradient: { type: 'linear', angle: 60, stops: twoStops } }); }],
    ['radial radius', (p) => { Object.assign(p._children.Background._children.Fill, { gradientEnabled: true, gradient: { type: 'radial', radiusX: 30, radiusY: 70, stops: twoStops } }); }],
    ['zIndex', (p) => { p.zIndex = 9; }],   // moves it to the top of the stack, over the others
  ];

  for (const [label, mutate] of mutations) {
    const url = urlFor(mutate);
    assert.ok(!seen.has(url), `"${label}" produced the same image as an earlier variant — the digest misses that field`);
    seen.add(url);
  }
});

/* ------------------------------------------------------------------ the creator is untouched */

test('authoring always sees real parts, never a baked one', () => {
  // Baking is a canvas concern. The component design surface renders parts through
  // InteractivePartRenderer directly rather than through CanvasControl, which is what keeps every
  // layer individually selectable, movable and paintable while authoring. That separation is true
  // by construction rather than by a flag, so it is exactly the kind of thing that gets broken by
  // a well-meaning refactor and noticed by nobody.
  const designer = readFileSync(path.join(SRC, 'sections/CustomDesignSurfaceEditor.svelte'), 'utf8');
  assert.match(designer, /import InteractivePartRenderer from '\.\.\/editor\/InteractivePartRenderer\.svelte'/,
    'the design surface should render parts directly');
  assert.ok(!/staticPartBaking/.test(designer), 'the design surface must never bake — authoring needs separate layers');

  const partRenderer = readFileSync(path.join(SRC, 'editor/InteractivePartRenderer.svelte'), 'utf8');
  assert.ok(!/staticPartBaking/.test(partRenderer),
    'baking belongs above the part renderer, or the creator inherits it');
});
