// materialRaster.test.js — a panel's finish drawn once into a bitmap (utils/materialRaster.js).
//
// The pixels are held to the live filter by browser-checks/panelMaterial.mjs, in Chromium. This
// covers the rules around them: how dense a raster is, what the SVG it is drawn from says, when two
// surfaces share one, and when its URL is let go of.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

import {
  MAX_RASTER_PIXELS,
  RETAINED_RASTERS,
  acquireMaterialRaster,
  materialRasterKey,
  materialRasterStats,
  materialRasterSvg,
  rasterPixels,
  rasterResolution,
  releaseMaterialRaster,
} from '../src/CE_Application/utils/materialRaster.js';
import { backgroundOpaqueInShape } from '../src/CE_Application/utils/materialLight.js';

// --- Density -----------------------------------------------------------------------------------------

test('a raster is as dense as the panel is on screen: zoom times the display', () => {
  assert.equal(rasterResolution(1200, 600, 1, 1), 1);
  assert.equal(rasterResolution(1200, 600, 1, 2), 2);
  assert.equal(rasterResolution(1200, 600, 0.5, 2), 1);
  assert.equal(rasterResolution(1200, 600, 1.5, 1.25), 1.88, 'rounded to hundredths, so a zoom\'s small steps share one');
});

test('a raster never has more pixels than the engines give a filter', () => {
  const k = rasterResolution(2000, 1200, 4, 2);
  const { pixelWidth, pixelHeight } = rasterPixels(2000, 1200, k);
  assert.ok(k < 8, 'lowered from the 8 asked for');
  assert.ok(pixelWidth * pixelHeight <= MAX_RASTER_PIXELS * 1.01, `${pixelWidth}×${pixelHeight}`);
  assert.equal(MAX_RASTER_PIXELS, 4096 * 4096);
});

test('a degenerate size or scale still gives a drawable raster', () => {
  assert.ok(rasterResolution(0, 0, 0, 0) > 0);
  assert.deepEqual(rasterPixels(10, 10, 0.01), { pixelWidth: 1, pixelHeight: 1 });
});

// --- The SVG it is drawn from --------------------------------------------------------------------------

test('the raster is the page\'s own filter on a rectangle of the layer\'s colour, in panel units', () => {
  const filterMarkup = '<filter xmlns="http://www.w3.org/2000/svg" id="material"><feTurbulence baseFrequency="0.075"/></filter>';
  const svg = materialRasterSvg({ filterMarkup, filterId: 'material', width: 900, height: 450, fill: 'rgb(94, 106, 94)', resolution: 2 });
  assert.match(svg, /^<svg xmlns="http:\/\/www\.w3\.org\/2000\/svg" width="1800" height="900" viewBox="0 0 900 450"/,
    'twice the pixels, the same panel units: the noise lands where the live filter puts it');
  assert.ok(svg.includes(`<defs>${filterMarkup}</defs>`), 'the filter verbatim: a raster cannot disagree with it');
  assert.match(svg, /<rect x="0" y="0" width="900" height="450" fill="rgb\(94, 106, 94\)" filter="url\(#material\)"\/>/);
});

test('every input a raster depends on is in its key', () => {
  const base = { filterMarkup: '<filter/>', width: 900, height: 450, fill: 'rgb(1, 2, 3)', resolution: 1 };
  const key = materialRasterKey(base);
  assert.equal(materialRasterKey({ ...base }), key);
  for (const [name, value] of [['filterMarkup', '<filter a="1"/>'], ['width', 901], ['height', 451], ['fill', 'rgb(1, 2, 4)'], ['resolution', 2]]) {
    assert.notEqual(materialRasterKey({ ...base, [name]: value }), key, name);
  }
});

// --- Sharing and letting go ----------------------------------------------------------------------------

function withRevokes(fn) {
  const original = URL.revokeObjectURL;
  const revoked = [];
  URL.revokeObjectURL = (url) => { revoked.push(url); };
  return Promise.resolve(fn(revoked)).finally(() => { URL.revokeObjectURL = original; });
}

const spec = (n, extra = {}) => ({ filterMarkup: `<filter n="${n}"/>`, filterId: 'material', width: 100, height: 50, fill: 'rgb(0, 0, 0)', resolution: 1, ...extra });

test('two surfaces showing the same finish draw it once', () => withRevokes(async (revoked) => {
  let draws = 0;
  const draw = async () => { draws += 1; return `blob:shared-${draws}`; };
  const a = acquireMaterialRaster(spec('shared'), draw);
  const b = acquireMaterialRaster(spec('shared'), draw);
  assert.equal(a.key, b.key);
  assert.equal(await a.promise, 'blob:shared-1');
  assert.equal(await b.promise, 'blob:shared-1');
  assert.equal(draws, 1);
  releaseMaterialRaster(a.key);
  releaseMaterialRaster(b.key);
  assert.deepEqual(revoked, [], 'kept a while for the surface that comes back');
  const again = acquireMaterialRaster(spec('shared'), draw);
  assert.equal(await again.promise, 'blob:shared-1', 'and found again without drawing');
  assert.equal(draws, 1);
  releaseMaterialRaster(again.key);
}));

test('a raster nothing shows is revoked once enough newer ones are waiting, never one in use', () => withRevokes(async (revoked) => {
  const draw = async (s) => `blob:${s.filterMarkup}`;
  const held = acquireMaterialRaster(spec('held'), draw);
  await held.promise;
  const keys = [];
  for (let i = 0; i < RETAINED_RASTERS + 4; i++) {
    const r = acquireMaterialRaster(spec(`old${i}`), draw);
    await r.promise;
    keys.push(r.key);
    releaseMaterialRaster(r.key);
  }
  assert.ok(revoked.length >= 4, `the oldest unused are revoked (${revoked.length})`);
  assert.ok(revoked.includes('blob:<filter n="old0"/>'));
  assert.ok(!revoked.includes('blob:<filter n="held"/>'), 'the one a surface shows stays');
  assert.ok(materialRasterStats().unused <= RETAINED_RASTERS);
  releaseMaterialRaster(held.key);
}));

test('a raster let go of before it finished drawing is revoked when it does', () => withRevokes(async (revoked) => {
  let finish;
  const draw = () => new Promise((resolve) => { finish = resolve; });
  const slow = acquireMaterialRaster(spec('slow'), draw);
  releaseMaterialRaster(slow.key);
  // Push it out of the unused list while it is still drawing.
  for (let i = 0; i < RETAINED_RASTERS + 2; i++) {
    const r = acquireMaterialRaster(spec(`push${i}`), async () => `blob:push${i}`);
    await r.promise;
    releaseMaterialRaster(r.key);
  }
  await Promise.resolve();
  finish('blob:slow');
  await slow.promise;
  assert.ok(revoked.includes('blob:slow'));
}));

test('an engine that will not draw it leaves the surface on the live filter', async () => {
  const failing = acquireMaterialRaster(spec('fails'), async () => { throw new Error('tainted'); });
  assert.equal(await failing.promise, null);
  releaseMaterialRaster(failing.key);
  const refused = acquireMaterialRaster(spec('refuses'), async () => null);
  assert.equal(await refused.promise, null);
  releaseMaterialRaster(refused.key);
});

// --- When a background's light can be laid over it -------------------------------------------------------

const solid = (extra = {}) => ({ colour: 'FF4A5548', solidBlend: 'normal', solidClipMode: 'shape', ...extra });
const opaque = (fill, more = {}) => backgroundOpaqueInShape({ fill, visibleLayers: ['solid'], ...more });

test('an opaque solid fill within its shape takes the light maps', () => {
  assert.equal(opaque(solid()), true);
  assert.equal(opaque(solid({ colour: '4A5548' })), true, 'six digits are opaque');
  assert.equal(opaque(solid({ colour: '#FF4A5548' })), true);
  assert.equal(opaque(solid(), { visibleLayers: ['solid', 'gradient'] }), true, 'a gradient over an opaque solid, clipped alike');
});

test('a translucent fill keeps the filter: under it the material all but vanishes, and laid-over light would not', () => {
  assert.equal(opaque(solid({ colour: '11FFFFFF' })), false, 'the default Group wash');
  assert.equal(opaque(solid({ colour: 'FE4A5548' })), false);
});

test('anything that paints outside the shape the light is clipped to keeps the filter', () => {
  assert.equal(opaque(solid({ solidClipMode: 'none' })), false);
  assert.equal(opaque(solid({ solidClipMode: 'border-inner' })), false, 'the border band would go unlit');
  assert.equal(opaque(solid({ gradientClipMode: 'none' }), { visibleLayers: ['solid', 'gradient'] }), false);
  assert.equal(opaque(solid(), { layerHasEffects: (id) => id === 'solid' }), false, 'a layer\'s own shadow reaches outside');
  assert.equal(opaque(solid(), { borderHasEffects: true }), false);
});

test('a background with no opaque solid under it, or one painted elsewhere, keeps the filter', () => {
  assert.equal(opaque(solid(), { visibleLayers: ['gradient'] }), false);
  assert.equal(opaque(solid({ solidBlend: 'multiply' })), false);
  assert.equal(opaque(solid(), { absorbFill: true }), false);
  assert.equal(opaque(null), false);
  assert.equal(opaque(solid({ colour: 'not a colour' })), false);
});

// --- Where it is used ----------------------------------------------------------------------------------

test('both panel surfaces draw the solid layer through PanelSolidLayer, and no live filter of their own', () => {
  for (const file of ['PanelSurface.svelte', 'PanelPreviewSurface.svelte']) {
    const source = readFileSync(new URL(`../src/CE_Application/editor/${file}`, import.meta.url), 'utf8');
    assert.match(source, /<PanelSolidLayer\b/, file);
    assert.doesNotMatch(source, /filter: url\(#\$\{panelMaterialId\}\)/, `${file} no longer puts the filter on the layer itself`);
  }
});

test('a picture draws the finish from the filter, not from the screen\'s bitmaps', () => {
  const layer = readFileSync(new URL('../src/CE_Application/editor/PanelSolidLayer.svelte', import.meta.url), 'utf8');
  assert.match(layer, /data-picture-style=\{url \? liveStyle : undefined\}/);
  const surface = readFileSync(new URL('../src/CE_Panel/components/EffectSurfaceActive.svelte', import.meta.url), 'utf8');
  assert.match(surface, /data-picture-style=\{lightUrls \?/);
  assert.match(surface, /class="material-light" data-picture-skip/);
  const picture = readFileSync(new URL('../src/CE_Application/utils/domPicture.js', import.meta.url), 'utf8');
  assert.match(picture, /getAttribute\?\.\('data-picture-style'\)/);
  assert.match(picture, /hasAttribute\?\.\('data-picture-skip'\)/);
});

test('a control\'s background tells its surface what the light may be laid over', () => {
  const renderer = readFileSync(new URL('../src/CE_Panel/components/BackgroundRenderer.svelte', import.meta.url), 'utf8');
  assert.match(renderer, /target="background" \{materialShape\}/);
  assert.match(renderer, /clip: fillLayerClipCSS\('solid'\)/);
});
