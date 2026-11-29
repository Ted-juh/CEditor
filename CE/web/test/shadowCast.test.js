// shadowCast.test.js — when a control's shadows and bevel are cast from a still silhouette instead of
// filtering the live control (utils/shadowCast.js, components/ShadowCast.svelte), and what that
// silhouette is. The pixels are held to the live filter in Chromium by browser-checks/
// joystickShowcase.mjs, and the frame rate in WebKitGTK by browser-checks/webkitgtk/joystickMotion.js.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  backgroundSilhouette, keepsCoverage, shadowCastShape, shadowReach, silhouetteMarkup, silhouettePath,
} from '../src/CE_Application/utils/shadowCast.js';
import { joystickSilhouette } from '../src/CE_Application/utils/joystickLayout.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { materialRasterKey, materialRasterSvg } from '../src/CE_Application/utils/materialRaster.js';

const pad = (fields = {}) => {
  const control = createControl('VectorJoystick');
  Object.assign(control._children.Joystick, fields);
  return control;
};
const background = (edit = (bg) => bg) => edit(structuredClone(createControl('VectorJoystick')._children.Background));

test('an opaque background is its rounded box; the pad, its own rectangle with its edge', () => {
  assert.deepEqual(backgroundSilhouette(background(), 200, 170), { part: { x: 0, y: 0, width: 200, height: 170, radii: [8, 8, 8, 8], stroke: 0 } });
  const own = joystickSilhouette(pad({ gridColour: '80FFFFFF' }), 200, 170);
  assert.deepEqual({ ...own, stroke: +own.stroke.toFixed(3) }, { x: 8, y: 8, width: 184, height: 154, radii: [3, 3, 3, 3], stroke: 0.502 });
  assert.equal(joystickSilhouette(pad({ padColour: 'C0141414' }), 200, 170), null, 'a translucent pad: its alpha is the puck\'s and the trail\'s too');
  assert.ok(joystickSilhouette(pad({ padColour: '141414' }), 200, 170), 'six digits is opaque');
});

test('the silhouette is the union of the background and the pad, the pad alone, or none', () => {
  const own = joystickSilhouette(pad(), 200, 170);
  const both = shadowCastShape({ background: background(), own, width: 200, height: 170 });
  assert.equal(both.parts.length, 2, 'a pad can reach past a background\'s rounded corners');
  assert.deepEqual(shadowCastShape({ background: null, own, width: 200, height: 170 }), { parts: [own] });
  const none = background((bg) => { bg._children.Fill.solidEnabled = false; bg._children.Border.enabled = false; return bg; });
  assert.deepEqual(backgroundSilhouette(none, 200, 170), { empty: true });
  assert.deepEqual(shadowCastShape({ background: none, own, width: 200, height: 170 }), { parts: [own] });
  assert.equal(shadowCastShape({ background: none, own: null, width: 200, height: 170 }), null, 'nothing known: the live filter');
  assert.equal(shadowCastShape({ background: background(), own, width: 200, height: 170, filtered: true }), null, 'a blur on the content spreads its alpha');
});

test('a background whose alpha is not its shape keeps the live filter', () => {
  const cases = {
    'a translucent fill': (bg) => { bg._children.Fill.colour = '80121212'; },
    'a border alone': (bg) => { bg._children.Fill.solidEnabled = false; },
    'a shadow of its own': (bg) => { bg._children.Effects = { _children: { Shadows: { items: [{ enabled: true, type: 'drop', blur: 4, offsetX: 0, offsetY: 2, colour: '80000000' }] } } }; },
    'a blur of its own': (bg) => { bg._children.Effects = { _children: { Filters: { blur: 2 } } }; },
    'chamfered corners, which only a clip-path draws': (bg) => { Object.assign(bg._children.Corners, { style: 'chamfer', radius: 10 }); },
    'a fill clipped other than to its shape': (bg) => { bg._children.Fill.solidClipMode = 'none'; },
  };
  for (const [name, edit] of Object.entries(cases)) {
    assert.equal(backgroundSilhouette(background((bg) => { edit(bg); return bg; }), 200, 170), null, name);
  }
  assert.ok(keepsCoverage({ _children: { Material: { enabled: true }, Filters: { brightness: 80 } } }), 'light and colour leave the coverage as it is');
});

test('a silhouette is drawn as a rounded rectangle, its radii clamped as CSS clamps them', () => {
  assert.equal(silhouettePath({ x: 8, y: 8, width: 184, height: 154, radii: [3, 3, 3, 3] }),
    'M 11 8 H 189 A 3 3 0 0 1 192 11 V 159 A 3 3 0 0 1 189 162 H 11 A 3 3 0 0 1 8 159 V 11 A 3 3 0 0 1 11 8 Z');
  assert.equal(silhouettePath({ x: 0, y: 0, width: 20, height: 10, radii: [999, 999, 999, 999] }),
    'M 5 0 H 15 A 5 5 0 0 1 20 5 V 5 A 5 5 0 0 1 15 10 H 5 A 5 5 0 0 1 0 5 V 5 A 5 5 0 0 1 5 0 Z', 'a pill');
  assert.equal(silhouettePath({ x: 0, y: 0, width: 10, height: 10, radii: [0, 0, 0, 0] }), 'M 0 0 H 10 L 10 0 V 10 L 10 10 H 0 L 0 10 V 0 L 0 0 Z');
  const markup = silhouetteMarkup([{ x: 0, y: 0, width: 10, height: 10, radii: [0, 0, 0, 0], stroke: 0 }, { x: 2, y: 2, width: 6, height: 6, radii: [1, 1, 1, 1], stroke: 0.25 }], 'cast');
  assert.match(markup, /^<g filter="url\(#cast\)"><path d="[^"]+" fill="#000"\/><path d="[^"]+" fill="#000" stroke="rgba\(0,0,0,0.25\)" stroke-width="1"\/><\/g>$/);
});

test('the region a cast covers is the reach of its own shadows, as the live filter\'s is', () => {
  assert.equal(shadowReach([]), 1);
  assert.equal(shadowReach([{ x: 2, y: -3, spread: 1, blur: 4 }, { x: 0, y: 0, spread: 0, blur: 1 }]), 18);
});

test('a cast\'s raster is its silhouette under the filter, over the region its shadows reach', () => {
  const body = silhouetteMarkup([{ x: 0, y: 0, width: 200, height: 170, radii: [8, 8, 8, 8], stroke: 0 }], 'cast');
  const spec = { filterMarkup: '<filter id="cast"/>', filterId: 'cast', width: 236, height: 206, fill: '', resolution: 2, origin: [-18, -18], body };
  const svg = materialRasterSvg(spec);
  assert.match(svg, /width="472" height="412" viewBox="-18 -18 236 206"/);
  assert.ok(svg.includes(body) && !svg.includes('<rect'), 'the silhouette in place of the rectangle');
  const plain = { filterMarkup: '<filter id="m"/>', width: 10, height: 10, fill: '#fff', resolution: 1 };
  assert.equal(materialRasterKey(plain), JSON.stringify(['<filter id="m"/>', 10, 10, '#fff', 1]), 'a material\'s key is as it was');
  assert.notEqual(materialRasterKey(spec), materialRasterKey({ ...spec, body: body.replace('8 8', '9 9') }), 'another silhouette, another raster');
  assert.notEqual(materialRasterKey(spec), materialRasterKey({ ...spec, origin: [-20, -20] }));
});
