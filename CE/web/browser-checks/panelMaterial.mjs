/**
 * A panel's finish is drawn once into a bitmap, and the bitmap is the filter's own pixels.
 *
 * The surfaces used to leave the set's material (a lit SVG filter) live under the panel, and an
 * engine that re-runs it for every repaint drew a hammertone panel with something moving on it at
 * 2 fps (WebKitGTK without compositing; utils/materialRaster.js has the numbers). PanelSolidLayer
 * now paints a raster of the same filter. This holds, in Chromium (WebView2's engine):
 *
 *   - every material kind ends up drawn from a bitmap, on both surfaces, with no filter on screen,
 *     and the bitmap is the live filter's picture to the pixel (the preview surface's four corner
 *     pixels, under its rounded clip, aside);
 *   - a zoom keeps the bitmap on screen until a denser one replaces it, and that one matches the
 *     live filter at the new zoom;
 *   - a new colour drops the old bitmap at once (the live filter draws meanwhile), then rasters;
 *     a new opacity alone keeps it;
 *   - a surface mounted hidden is rastered once it is shown;
 *   - a section's and a control's background that is opaque within its shape has its light drawn
 *     once and laid over it, with no material filter left live, and to the filter's pixels but for
 *     antialiased corners; a translucent one keeps its filter;
 *   - File → Export Picture draws every finish from its filter, at its own scale, not the screen's
 *     bitmaps enlarged.
 *
 * The frame rate this is for is WebKitGTK's, and is measured by hand there on the same page:
 * webkitgtk/panelMaterial.py says how. On 2026-11-29 that was 6 frames in 3 s before (Laboratory,
 * both surfaces) and 186 after, the same as Gemstone's with no finish at all; with a section and a
 * row of controls on the panel, 6-7 again until their light was drawn once too, then 184-187.
 *
 * PANEL_MATERIAL_OUT=<dir> keeps the screenshots. PANEL_MATERIAL_URL=<base> runs against a dev server
 * (`npx vite --config browser-checks/vite.config.mjs --port 5310`) instead of the built dist-scenery.
 */
import { chromium } from 'playwright-core';
import { createServer } from 'node:http';
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { chromiumLaunchOptions } from './chromiumLaunch.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const ROOT = join(HERE, '../dist-scenery');
const OUT = process.env.PANEL_MATERIAL_OUT ?? '';
const TYPES = {
  '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css',
  '.png': 'image/png', '.svg': 'image/svg+xml', '.json': 'application/json', '.woff2': 'font/woff2',
  '.woff': 'font/woff', '.ttf': 'font/ttf', '.otf': 'font/otf',
};
const server = createServer(async (req, res) => {
  const url = decodeURIComponent(req.url.split('?')[0]);
  try {
    const body = await readFile(join(ROOT, url));
    res.writeHead(200, { 'content-type': TYPES[extname(url)] ?? 'application/octet-stream' });
    res.end(body);
  } catch {
    res.writeHead(404);
    res.end();
  }
});
await new Promise((resolve) => server.listen(0, resolve));

const browser = await chromium.launch(chromiumLaunchOptions());
const page = await browser.newPage({ viewport: { width: 1900, height: 1000 }, deviceScaleFactor: 1 });
const errors = [];
page.on('pageerror', (error) => errors.push(String(error).slice(0, 300)));

const W = 900;
const H = 450;
const pm = (fn, arg) => page.evaluate(fn, arg);

async function screenshot(name, whole = false) {
  await pm(() => window.__panelMaterial.hideMovers());
  await page.waitForTimeout(150);
  const box = await pm((w) => window.__panelMaterial.box(w), whole);
  const png = await page.screenshot({ clip: box });
  if (OUT) { await mkdir(OUT, { recursive: true }); await writeFile(join(OUT, `${name}.png`), png); }
  return `data:image/png;base64,${png.toString('base64')}`;
}

/** The live filter's picture of a panel, the way the surfaces drew it before. */
async function liveShot(args, name) {
  await pm((a) => window.__panelMaterial.show(a), { ...args, raster: false, width: W, height: H });
  const layer = await pm(() => window.__panelMaterial.layer());
  assert.match(layer.filter, /url\("?#panel-material-/, `${name}: the comparison is drawn by the live filter`);
  return screenshot(`${name}-live`);
}

/** Same picture? Four pixels may differ: the preview surface's corners, under its rounded clip. */
function assertSame(cmp, what) {
  assert.ok(!cmp.sizeMismatch, `${what}: ${cmp.sizeMismatch}`);
  assert.ok(cmp.far * W * H <= 4 || cmp.far <= 0.0001, `${what}: ${(cmp.far * 100).toFixed(4)}% of pixels far from the live filter, at ${cmp.where.join(' ')}`);
  assert.ok(cmp.mean < 0.05, `${what}: mean difference ${cmp.mean.toFixed(3)} levels`);
}

try {
  const base = process.env.PANEL_MATERIAL_URL || `http://127.0.0.1:${server.address().port}`;
  await page.goto(`${base}/panelMaterial.html`);
  await page.waitForFunction(() => !!window.__panelMaterial, null, { timeout: 180000 });

  // --- Every kind, drawn from a bitmap that is the filter's picture ------------------------------
  const cases = [
    ['laboratory', 'edit', 'hammer'], ['laboratory', 'preview', 'hammer'],
    ['tolex', 'preview', 'leather'], ['machined', 'edit', 'blast'], ['lever-dial', 'preview', 'brushed'],
    ['obsidian', 'edit', 'glass'], ['ember', 'preview', 'rubber'],
  ];
  for (const [setId, mode, kind] of cases) {
    const live = await liveShot({ setId, mode }, `${setId}-${mode}`);
    await pm((a) => window.__panelMaterial.show(a), { setId, mode, width: W, height: H });
    const ready = await pm(() => window.__panelMaterial.rasterReady(20000));
    assert.equal(ready.ready, true, `${setId} (${kind}) on the ${mode} surface is drawn from a bitmap within 20 s`);
    const layer = await pm(() => window.__panelMaterial.layer());
    assert.equal(layer.filter, 'none', `${setId}: no filter left on screen`);
    assert.match(layer.image, /^url\("?blob:/);
    assert.match(layer.pictureStyle ?? '', /filter: url\(#panel-material-/, 'a picture is told to draw the filter');
    const cmp = await pm(([a, b]) => window.__panelMaterial.compare(a, b), [live, await screenshot(`${setId}-${mode}-raster`)]);
    assertSame(cmp, `${setId} (${kind}), ${mode}`);
    console.log(`  ok  ${kind.padEnd(7)} ${setId} on the ${mode} surface: a bitmap in ${ready.ms} ms, the live filter's pixels (max ${cmp.max}, mean ${cmp.mean.toFixed(4)})`);
  }

  await pm(() => window.__panelMaterial.show({ setId: 'gemstone', mode: 'edit', width: 900, height: 450 }));
  await page.waitForTimeout(400);
  const plain = await pm(() => window.__panelMaterial.layer());
  assert.equal(plain.raster, false);
  assert.equal(plain.filter, 'none');
  assert.equal(plain.image, 'none');
  console.log('  ok  a set with no finish: neither a filter nor a bitmap');

  // --- A zoom: the bitmap stays until a denser one is ready -----------------------------------------
  await pm((a) => window.__panelMaterial.show(a), { setId: 'laboratory', mode: 'edit', width: W, height: H });
  const first = await pm(() => window.__panelMaterial.rasterReady(20000));
  assert.deepEqual(await pm(() => window.__panelMaterial.rasterSize()), { width: W, height: H });
  const zooming = await pm(() => window.__panelMaterial.update({ scale: 2 }));
  assert.equal(zooming.raster, true, 'the zoom does not fall back to the live filter');
  assert.equal(zooming.filter, 'none');
  const denser = await pm((previous) => window.__panelMaterial.rasterReady(20000, previous), first.image);
  assert.equal(denser.ready, true, 'a denser bitmap replaces it');
  assert.deepEqual(await pm(() => window.__panelMaterial.rasterSize()), { width: W * 2, height: H * 2 });
  const zoomedRaster = await screenshot('zoom2-raster');
  const zoomedLive = await liveShot({ setId: 'laboratory', mode: 'edit', scale: 2 }, 'zoom2');
  const zoomCmp = await pm(([a, b]) => window.__panelMaterial.compare(a, b), [zoomedLive, zoomedRaster]);
  assert.ok(zoomCmp.far <= 0.0001 && zoomCmp.mean < 0.05, `at 2× the bitmap is the live filter's picture (far ${zoomCmp.far}, mean ${zoomCmp.mean})`);
  console.log(`  ok  a zoom keeps the bitmap until a ${W * 2}×${H * 2} one is ready (${denser.ms} ms), the filter's pixels at 2× (max ${zoomCmp.max})`);

  // --- Mounted hidden: rastered once it is shown -------------------------------------------------------
  await pm((a) => window.__panelMaterial.show(a), { setId: 'laboratory', mode: 'preview', width: W, height: H, hidden: true });
  const unseen = await pm(() => window.__panelMaterial.rasterReady(1500));
  assert.equal(unseen.ready, false, 'a hidden surface has no box to raster');
  await pm(() => window.__panelMaterial.reveal());
  const seen = await pm(() => window.__panelMaterial.rasterReady(20000));
  assert.equal(seen.ready, true, 'and is rastered once it is shown');
  console.log(`  ok  a surface mounted hidden is rastered when it is shown (${seen.ms} ms)`);

  // --- A new colour: the old bitmap goes at once ----------------------------------------------------
  await pm((a) => window.__panelMaterial.show(a), { setId: 'laboratory', mode: 'preview', width: W, height: H });
  const before = await pm(() => window.__panelMaterial.rasterReady(20000));
  const recoloured = await pm(() => window.__panelMaterial.update({ bgColour: 'FF6A3A2A' }));
  assert.equal(recoloured.raster, false, 'a bitmap of the old colour is never shown under the new one');
  assert.match(recoloured.filter, /url\("?#panel-material-/, 'the live filter draws meanwhile');
  assert.equal(recoloured.background, 'rgb(106, 58, 42)');
  const after = await pm((previous) => window.__panelMaterial.rasterReady(20000, previous), before.image);
  assert.equal(after.ready, true, 'and the new colour is rastered');
  const recolouredRaster = await screenshot('recolour-raster');
  const recolouredLive = await liveShot({ setId: 'laboratory', mode: 'preview', bgColour: 'FF6A3A2A' }, 'recolour');
  assertSame(await pm(([a, b]) => window.__panelMaterial.compare(a, b), [recolouredLive, recolouredRaster]), 'the recoloured bitmap');
  console.log(`  ok  a new colour drops the old bitmap at once and rasters the new one (${after.ms} ms)`);

  // Only the colour's alpha: the layer's opacity changes, the bitmap's pixels do not.
  await pm((a) => window.__panelMaterial.show(a), { setId: 'laboratory', mode: 'preview', width: W, height: H, bgColour: 'FF6A3A2A' });
  const opaque = await pm(() => window.__panelMaterial.rasterReady(20000));
  const translucent = await pm(() => window.__panelMaterial.update({ bgColour: '806A3A2A' }));
  assert.equal(translucent.raster, false, 'a new look is never shown with a bitmap until it is checked');
  const same = await pm(() => window.__panelMaterial.rasterReady(20000));
  assert.equal(same.ready, true, 'the same pixels come back under the new opacity');
  assert.equal(same.image, opaque.image, 'without drawing them again');
  console.log(`  ok  a change of opacity alone keeps the bitmap (${same.ms} ms)`);

  // --- Sections and controls: the light laid over their live backgrounds -----------------------------
  // One Laboratory section under four moving bars drew 6 frames in 3 s in WebKitGTK once the panel
  // was rastered: its background's material was the same live filter. A background that is opaque
  // within its shape now has its light drawn once and laid over it (EffectSurfaceActive).
  const TYPES = ['Button', 'ToggleButton', 'Meter', 'Envelope', 'Combobox', 'Knob', 'Listbox'];
  for (const setId of ['laboratory', 'console', 'carbon', 'obsidian']) {
    const live = await liveShot({ setId, mode: 'preview', group: true, types: TYPES }, `${setId}-controls`);
    await pm((a) => window.__panelMaterial.show(a), { setId, mode: 'preview', width: W, height: H, group: true, types: TYPES });
    await pm(() => window.__panelMaterial.rasterReady(20000));
    const lit = await pm(() => window.__panelMaterial.lightsReady(20000, 3));
    assert.equal(lit.ready, true, `${setId}: the section's and the controls' materials are drawn as light maps (${JSON.stringify(lit)})`);
    const cmp = await pm(([a, b]) => window.__panelMaterial.compare(a, b), [live, await screenshot(`${setId}-controls-light`)]);
    assert.ok(!cmp.sizeMismatch, cmp.sizeMismatch);
    assert.ok(cmp.far <= 0.001, `${setId}: ${(cmp.far * 100).toFixed(4)}% of pixels far from the live filter, at ${cmp.where.join(' ')}`);
    assert.ok(cmp.mean < 0.5, `${setId}: mean difference ${cmp.mean.toFixed(3)} levels`);
    console.log(`  ok  ${setId}: a section and ${lit.overlaid - 1} controls lit by maps, no material filter live, the filter's pixels but for corners (max ${cmp.max}, mean ${cmp.mean.toFixed(3)}, ${(cmp.far * 100).toFixed(3)}% far)`);
  }

  // A translucent section keeps the filter: under it a material all but vanishes, laid-over light would not.
  await pm((a) => window.__panelMaterial.show(a), { setId: 'laboratory', mode: 'preview', width: W, height: H, group: true, sectionColour: '40FFFFFF' });
  await pm(() => window.__panelMaterial.rasterReady(20000));
  await page.waitForTimeout(800);
  const wash = await pm(() => window.__panelMaterial.lights());
  assert.equal(wash.overlaid, 0, 'no light maps over a translucent section');
  assert.equal(wash.liveMaterials, 1, 'its live filter stays');
  console.log('  ok  a translucent section keeps its live filter');

  // A picture of a lit section draws its filter, not the maps.
  await pm((a) => window.__panelMaterial.show(a), { setId: 'laboratory', mode: 'preview', width: W, height: H, group: true });
  await pm(() => window.__panelMaterial.rasterReady(20000));
  await pm(() => window.__panelMaterial.lightsReady(20000));
  const sectionShot = await screenshot('section-picture-screen', true);
  const sectionPicture = await pm(() => window.__panelMaterial.picture(1));
  assert.equal(sectionPicture.sectionFilter, true, 'the picture\'s copy of the section carries its filter');
  assert.equal(sectionPicture.carriesLight, false, 'and not the light maps');
  assert.equal(sectionPicture.carriesBitmap, false);
  assert.deepEqual(sectionPicture.unresolved, []);
  const sectionCmp = await pm(([a, b]) => window.__panelMaterial.compare(a, b), [sectionShot, sectionPicture.url]);
  assert.ok(!sectionCmp.sizeMismatch, sectionCmp.sizeMismatch);
  assert.ok(sectionCmp.mean < 0.5, `the picture is the screen's section (mean ${sectionCmp.mean.toFixed(3)}, max ${sectionCmp.max})`);
  console.log(`  ok  Export Picture draws a lit section from its filter (against the screen: mean ${sectionCmp.mean.toFixed(3)})`);

  // --- A picture draws the filter ---------------------------------------------------------------------
  await pm((a) => window.__panelMaterial.show(a), { setId: 'laboratory', mode: 'preview', width: W, height: H });
  await pm(() => window.__panelMaterial.rasterReady(20000));
  // A picture is of the surface, border and all.
  const shot = await screenshot('picture-screen', true);
  const picture = await pm(() => window.__panelMaterial.picture(1));
  assert.equal(picture.usesFilter, true, 'the picture\'s copy of the layer carries the filter and its definition');
  assert.equal(picture.carriesBitmap, false, 'and not the screen\'s bitmap');
  assert.deepEqual(picture.unresolved, []);
  const pictureCmp = await pm(([a, b]) => window.__panelMaterial.compare(a, b), [shot, picture.url]);
  assert.ok(!pictureCmp.sizeMismatch, pictureCmp.sizeMismatch);
  assert.ok(pictureCmp.mean < 0.5, `the picture is the screen's finish (mean ${pictureCmp.mean.toFixed(3)}, max ${pictureCmp.max})`);
  console.log(`  ok  Export Picture draws the finish from the filter (against the screen: mean ${pictureCmp.mean.toFixed(3)})`);

  assert.deepEqual(errors, [], 'the page must render without throwing');
  console.log('panelMaterial: a panel finish is drawn once, and draws the same');
} finally {
  await browser.close();
  server.close();
}
