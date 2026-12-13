/**
 * The static-part bake against the live renderer, in Chromium: `node browser-checks/partBake.mjs`
 * after `vite build --config browser-checks/vite.config.mjs`. partBake.entry.js has the cases; this
 * compares each one's live drawing with its baked one, pixel by pixel.
 *
 * WHAT COUNTS AS THE SAME. The live part is HTML and CSS (or an inline SVG) and the baked one is an
 * SVG drawn through an <img>, so the two are rasterised by different code and their antialiased
 * edges differ by a few levels. Two measures, both per case:
 *   off     pixels more than 64 levels apart whose value is not found within one pixel either way:
 *           a shape in the wrong place, the wrong colour, missing. None are allowed. (64, a quarter
 *           of the range, and not the 48 fromSelection.mjs uses: one edge pixel of a 3px curved
 *           stroke comes out 52 apart even when the baked element is the live one attribute for
 *           attribute, so that much is the rasteriser's and not the drawing's.)
 *   mean    the mean difference over the case, in levels. Edges cost up to 0.4. Held against the
 *           bake as it was before 2026-12-12, the cases it could already draw came out at 6.3 to
 *           9.3 for a gradient at 45, 120 and 300 degrees, 6.7 for a faded box with a border, and
 *           77.6 for a radial gradient whose stops were stored out of order. At most 1.
 */
import { chromium } from 'playwright-core';
import { createServer } from 'node:http';
import { readFile, writeFile } from 'node:fs/promises';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { chromiumLaunchOptions } from './chromiumLaunch.mjs';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '../dist-scenery');
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.png': 'image/png' };
const server = createServer(async (req, res) => {
  try {
    const body = await readFile(join(ROOT, decodeURIComponent(req.url.split('?')[0])));
    res.writeHead(200, { 'content-type': TYPES[extname(req.url)] ?? 'application/octet-stream' });
    res.end(body);
  } catch { res.writeHead(404); res.end('not found'); }
});
await new Promise((resolve) => server.listen(0, resolve));

const browser = await chromium.launch({ ...chromiumLaunchOptions(), args: ['--no-sandbox'] });
const failures = [];
const check = (name, fn) => {
  try { fn(); console.log(`  ok  ${name}`); } catch (error) { failures.push(`${name}: ${error.message}`); console.log(`  FAIL ${name}\n       ${error.message}`); }
};

// At 1x and at 2x: an <img> is drawn at the device's resolution, and the bake's claim is that an
// SVG stays as sharp as the live part at any of them.
for (const scale of [1, 2]) {
  const page = await browser.newPage({ viewport: { width: 1300, height: 420 }, deviceScaleFactor: scale });
  page.on('pageerror', (error) => failures.push(String(error)));
  await page.goto(`http://127.0.0.1:${server.address().port}/partBake.html`);
  await page.waitForFunction(() => window.__partBake);
  await page.waitForTimeout(800);
  const state = await page.evaluate(() => window.__partBake);
  const counts = await page.evaluate((name) => ({
    live: document.querySelectorAll(`#live [data-part-name="${name}"]`).length,
    baked: document.querySelectorAll(`#baked [data-part-name="${name}"]`).length,
    bakedLiveParts: [...document.querySelectorAll('#baked [data-part-name]')].filter((el) => el.dataset.partName !== name).map((el) => el.dataset.partName),
  }), state.bakedName);

  if (scale === 1) {
    check('every case bakes whole, and its live copy is not baked at all', () => {
      assert.deepEqual(state.refusals, [], 'a part the cases expect to bake is refused');
      assert.equal(counts.live, 0, 'the live panel has baked parts: a case has four parts or more');
      assert.equal(counts.baked, state.cases.length, 'one baked image per case');
      assert.deepEqual(counts.bakedLiveParts, [], 'parts left live beside a baked image');
    });
  }

  const live = await page.locator('#live .panel').screenshot();
  const baked = await page.locator('#baked .panel').screenshot();
  await writeFile(join(ROOT, `partBake-${scale}x-live.png`), live);
  await writeFile(join(ROOT, `partBake-${scale}x-baked.png`), baked);
  const result = await page.evaluate(async ([a, b, cases, s]) => {
    const load = (src) => new Promise((resolve) => { const img = new Image(); img.onload = () => resolve(img); img.src = src; });
    const [ia, ib] = await Promise.all([load(a), load(b)]);
    const w = Math.min(ia.width, ib.width);
    const h = Math.min(ia.height, ib.height);
    const pixels = (img) => { const c = document.createElement('canvas'); c.width = w; c.height = h; const x = c.getContext('2d'); x.drawImage(img, 0, 0); return x.getImageData(0, 0, w, h).data; };
    const pa = pixels(ia);
    const pb = pixels(ib);
    const apart = (p, i, q, j) => Math.max(Math.abs(p[i] - q[j]), Math.abs(p[i + 1] - q[j + 1]), Math.abs(p[i + 2] - q[j + 2]));
    const foundNear = (p, q, x, y) => {
      for (let dy = -1; dy <= 1; dy += 1) for (let dx = -1; dx <= 1; dx += 1) {
        const nx = x + dx; const ny = y + dy;
        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
        if (apart(p, (y * w + x) * 4, q, (ny * w + nx) * 4) <= 64) return true;
      }
      return false;
    };
    const out = document.createElement('canvas'); out.width = w; out.height = h;
    const ctx = out.getContext('2d'); const img = ctx.createImageData(w, h);
    const rows = cases.map((c) => {
      let off = 0; let sum = 0; let worst = 0; let n = 0;
      for (let y = Math.round(c.y * s); y < Math.round((c.y + c.size) * s) && y < h; y += 1) {
        for (let x = Math.round(c.x * s); x < Math.round((c.x + c.size) * s) && x < w; x += 1) {
          const i = (y * w + x) * 4;
          const d = apart(pa, i, pb, i);
          const bad = d > 64 && (!foundNear(pa, pb, x, y) || !foundNear(pb, pa, x, y));
          if (bad) off += 1;
          sum += d; worst = Math.max(worst, d); n += 1;
          img.data[i] = bad ? 255 : Math.min(255, pa[i] / 3 + d * 4);
          img.data[i + 1] = bad ? 0 : pa[i + 1] / 3;
          img.data[i + 2] = bad ? 0 : pa[i + 2] / 3;
          img.data[i + 3] = 255;
        }
      }
      return { name: c.name, off, mean: sum / Math.max(1, n), worst };
    });
    ctx.putImageData(img, 0, 0);
    return { rows, size: [ia.width, ia.height, ib.width, ib.height], png: out.toDataURL('image/png') };
  }, [`data:image/png;base64,${live.toString('base64')}`, `data:image/png;base64,${baked.toString('base64')}`, state.cases, scale]);
  await writeFile(join(ROOT, `partBake-${scale}x-diff.png`), Buffer.from(result.png.split(',')[1], 'base64'));

  check(`${scale}x: the two panels are the same size`, () => assert.deepEqual(result.size.slice(0, 2), result.size.slice(2)));
  for (const row of result.rows) {
    if (process.env.PART_BAKE_VERBOSE) console.log(`      ${scale}x ${row.name}: off ${row.off}, mean ${row.mean.toFixed(3)}, worst ${row.worst}`);
    check(`${scale}x: ${row.name}`, () => {
      assert.equal(row.off, 0, `${row.off} pixels are not the live part's (see dist-scenery/partBake-${scale}x-diff.png)`);
      assert.ok(row.mean <= 1, `a mean difference of ${row.mean.toFixed(2)} levels (see dist-scenery/partBake-${scale}x-diff.png)`);
    });
  }
  await page.close();
}

await browser.close();
server.close();
if (failures.length) { console.error(`\nstatic part bake: ${failures.length} failed\n${failures.join('\n')}`); process.exit(1); }
console.log('static part bake: all checks passed');
