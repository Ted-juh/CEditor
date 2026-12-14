// The crossfader's handle styles as its own parts (models/crossfaderFormParts.js), held to the drawing
// they replace: each style, at the factory's size and the sets', at five mixes, drawn both ways by
// editor/CrossfaderRenderer.svelte and compared pixel by pixel (crossfaderParts.entry.js).
//
// Horizontal, every style is within 0.4% of its pixels, as the meter forms were held: what is left is
// the drawing's gain bars, which stop 4 px short of the middle. Upright, the plain styles match
// without gain bars; a blade's and a block's highlight and grip, and the gain bars, turn with the
// crossfader where the drawing kept them as they were, so those are reported and not held.
//
// A pixel counts as differing only where the other drawing has no such colour there or beside it
// (crossfaderParts.entry.js says why: Chromium 158 antialiases a <circle> and a path of arcs apart).
//
// Run:  node browser-checks/crossfaderParts.mjs
import { createServer } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { chromium } from 'playwright-core';
import { fileURLToPath } from 'node:url';
import { chromiumLaunchOptions } from './chromiumLaunch.mjs';

const server = await createServer({ configFile: false, plugins: [svelte()],
  root: fileURLToPath(new URL('.', import.meta.url)),
  cacheDir: fileURLToPath(new URL('../node_modules/.vite-crossfader-parts', import.meta.url)),
  optimizeDeps: { entries: ['crossfaderParts.html'] },
  define: { __APP_BUILD__: JSON.stringify({ sha: 'check', branch: 'check', version: '0.0.0' }) },
  server: { host: '127.0.0.1', port: 18791 }, logLevel: 'error' });
await server.listen();
const browser = await chromium.launch(chromiumLaunchOptions({ channel: 'msedge' }));
const page = await browser.newPage();
page.on('pageerror', (e) => console.error('PAGE', e.message));
await page.goto(`http://127.0.0.1:${server.httpServer.address().port}/crossfaderParts.html`, { timeout: 180000 });
await page.waitForFunction(() => window.ready, null, { timeout: 180000 });
const sizes = [
  { name: 'factory', x: {}, w: 200, h: 44 },
  { name: 'set 8/22 gains', x: { trackSize: 8, handleSize: 22, showGains: true }, w: 220, h: 42 },
  { name: 'set 2/34 blade', x: { trackSize: 2, handleSize: 34 }, w: 190, h: 62 },
];
const failures = [];
let worst = 0;
for (const style of ['default', 'round', 'ring', 'blade', 'block']) {
  for (const orientation of ['horizontal', 'vertical']) {
    for (const size of sizes) {
      const row = [];
      for (const mix of [0, 0.05, 0.5, 0.62, 1]) {
        const vertical = orientation === 'vertical';
        const spec = { x: { handleStyle: style, orientation, mix, ...size.x }, w: vertical ? size.h : size.w, h: vertical ? size.w : size.h };
        const r = await page.evaluate((s) => window.compare(s), spec);
        const pct = (100 * r.differ) / r.total;
        if (!r.partsOn) failures.push(`${style} ${orientation} ${size.name} ${mix}: not drawn with its parts`);
        // Held: horizontal, and upright where nothing turns (a plain handle, no gain bars).
        const held = !vertical || (!size.x.showGains && !['blade', 'block'].includes(style));
        const limit = vertical ? 0.1 : 0.4;
        if (held && pct > limit) failures.push(`${style} ${orientation} ${size.name} ${mix}: ${pct.toFixed(2)}% of its pixels differ (at most ${limit}%)`);
        if (held) worst = Math.max(worst, pct);
        row.push(`${mix}:${pct.toFixed(2)}%`);
      }
      console.log(`${style.padEnd(7)} ${orientation.padEnd(10)} ${size.name.padEnd(15)} ${row.join('  ')}`);
    }
  }
}
await browser.close();
await server.close();
if (failures.length) {
  console.log(`FAIL\n  ${failures.join('\n  ')}`);
  process.exit(1);
}
console.log(`crossfader parts: every style drawn as its handle style (worst held ${worst.toFixed(2)}% of its pixels)`);
