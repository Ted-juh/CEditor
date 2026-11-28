// The ribbon's three styles as its own parts (models/ribbonFormParts.js), held to the drawing they
// replace: each style, upright and horizontal, at rest and touched, bipolar and not, at five values,
// drawn both ways by editor/RibbonRenderer.svelte and compared pixel by pixel (ribbonParts.entry.js).
// Every state is held to 0.4% of its pixels, as the meter and crossfader forms were.
//
// Run:  node browser-checks/ribbonParts.mjs
import { createServer } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { chromium } from 'playwright-core';
import { fileURLToPath } from 'node:url';
import { chromiumLaunchOptions } from './chromiumLaunch.mjs';

const server = await createServer({ configFile: false, plugins: [svelte()],
  root: fileURLToPath(new URL('.', import.meta.url)),
  cacheDir: fileURLToPath(new URL('../node_modules/.vite-ribbon-parts', import.meta.url)),
  optimizeDeps: { entries: ['ribbonParts.html'] },
  define: { __APP_BUILD__: JSON.stringify({ sha: 'check', branch: 'check', version: '0.0.0' }) },
  server: { host: '127.0.0.1', port: 18792 }, logLevel: 'error' });
await server.listen();
const browser = await chromium.launch(chromiumLaunchOptions({ channel: 'msedge' }));
const page = await browser.newPage();
page.on('pageerror', (e) => console.error('PAGE', e.message));
await page.goto(`http://127.0.0.1:${server.httpServer.address().port}/ribbonParts.html`, { timeout: 180000 });
await page.waitForFunction(() => window.ready, null, { timeout: 180000 });
const failures = [];
let worst = 0;
for (const style of ['ribbon', 'wheel', 'wheel3d']) {
  for (const orientation of ['vertical', 'horizontal']) {
    for (const [name, extra] of [['rest', {}], ['bipolar', { bipolar: true }], ['set size 8', { indicatorSize: 8 }], ['touched', { __touch: true }]]) {
      const row = [];
      for (const value of [0, 0.05, 0.5, 0.62, 1]) {
        const vertical = orientation === 'vertical';
        const spec = { x: { style, orientation, value, ...extra }, w: vertical ? 44 : 160, h: vertical ? 160 : 44 };
        const r = await page.evaluate((s) => window.compare(s), spec);
        const pct = (100 * r.differ) / r.total;
        if (!r.partsOn) failures.push(`${style} ${orientation} ${name} ${value}: not drawn with its parts`);
        const held = true;
        if (held && pct > 0.4) failures.push(`${style} ${orientation} ${name} ${value}: ${pct.toFixed(2)}% of its pixels differ (at most 0.4%)`);
        if (held) worst = Math.max(worst, pct);
        row.push(`${value}:${pct.toFixed(2)}%`);
      }
      console.log(`${style.padEnd(8)} ${orientation.padEnd(10)} ${name.padEnd(11)} ${row.join('  ')}`);
    }
  }
}
await browser.close();
await server.close();
if (failures.length) {
  console.log(`FAIL\n  ${failures.join('\n  ')}`);
  process.exit(1);
}
console.log(`ribbon parts: every style drawn as its style (worst ${worst.toFixed(2)}% of its pixels)`);
