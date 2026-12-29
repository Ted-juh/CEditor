/**
 * A Free export shows "Made with CONspire" when it opens, for a few seconds and once a page; a Pro
 * export and an unstamped panel show nothing: `node browser-checks/playerMadeWith.mjs` after
 * `vite build --config browser-checks/vite.config.mjs`. Run by `npm run test:browser`.
 */
import { chromium } from 'playwright-core';
import { chromiumLaunchOptions } from './chromiumLaunch.mjs';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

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

const browser = await chromium.launch(chromiumLaunchOptions());
const page = await browser.newPage({ viewport: { width: 600, height: 300 } });
const errors = [];
page.on('pageerror', (error) => errors.push(String(error)));
const url = `http://127.0.0.1:${server.address().port}/playerMadeWith.html`;
const splash = () => page.evaluate(() => !!document.querySelector('[data-testid="made-with-conspire"]'));
const open = async (stamp) => {
  await page.goto(url);
  await page.waitForFunction(() => !!window.__player, null, { timeout: 20000 });
  await page.evaluate((s) => window.__player.load(s), stamp);
  await page.waitForTimeout(300);
};

let failed = false;
try {
  await open({ edition: 'free' });
  assert.equal(await splash(), true, 'a Free export shows the splash when it opens');
  assert.match(await page.textContent('[data-testid="made-with-conspire"]'), /Made with CONspire/);
  await page.evaluate(() => window.__player.load({ edition: 'free' }));
  await page.waitForFunction(() => !document.querySelector('[data-testid="made-with-conspire"]'), null, { timeout: 6000 });
  await page.evaluate(() => window.__player.load({ edition: 'free' }));
  await page.waitForTimeout(300);
  assert.equal(await splash(), false, 'it goes after a few seconds, and a reload of the panel in the same page does not bring it back');

  await open({ edition: 'free' });
  assert.equal(await splash(), true, 'it shows again the next time the plug-in opens');

  await open({ edition: 'pro', order: 'ORD-7' });
  assert.equal(await splash(), false, 'a Pro export shows nothing');
  // Hold the first frame as a slow panel does. The splash must not spend its
  // four seconds behind the loading screen.
  await page.goto(url);
  await page.waitForFunction(() => !!window.__player);
  await page.evaluate(() => {
    const frame = window.requestAnimationFrame;
    const pending = [];
    window.requestAnimationFrame = (fn) => pending.push(fn);
    window.__releaseFrames = () => {
      window.requestAnimationFrame = frame;
      for (const fn of pending) frame.call(window, fn);
    };
    window.__player.load({ edition: 'free' });
  });
  await page.waitForTimeout(4200);
  assert.equal(await splash(), false, 'the splash waits for the panel');
  await page.evaluate(() => window.__releaseFrames());
  await page.waitForSelector('[data-testid="made-with-conspire"]', { timeout: 6000 });

  await open(null);
  assert.equal(await splash(), false, 'nor does a panel with no stamp');
  assert.deepEqual(errors, [], `page errors: ${errors.join('; ')}`);
  console.log('playerMadeWith: Free exports show "Made with CONspire" when they open, Pro ones nothing — ok');
} catch (error) {
  failed = true;
  console.error('playerMadeWith FAILED:', error.message);
  await page.screenshot({ path: join(dirname(fileURLToPath(import.meta.url)), '../dist-scenery/playerMadeWith-failure.png') }).catch(() => {});
} finally {
  await browser.close();
  server.close();
}
process.exit(failed ? 1 : 0);
