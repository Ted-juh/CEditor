/**
 * CONspire's MIDI tab names what a device sends, and Pause does not lose a name (plan step 8.3).
 *
 * The names are read as each push of the engine's log arrives, in order, whatever is on screen. A
 * $derived did that only while something read it, and Pause stopped reading: an NRPN's selectors
 * that came in while paused and then left the 500-event window were never read, so its value had no
 * name; and a name was taken from the role's mapping at Resume, not at arrival. Both were found by
 * Codex in Chromium on #126, and both are here.
 *
 * Run by `npm run test:browser`.
 */
import { chromium } from 'playwright-core';
import { chromiumLaunchOptions } from './chromiumLaunch.mjs';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '../dist-scenery');
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css' };

const server = createServer(async (req, res) => {
  try {
    const body = await readFile(join(ROOT, decodeURIComponent(req.url.split('?')[0])));
    res.writeHead(200, { 'content-type': TYPES[extname(req.url)] ?? 'application/octet-stream' });
    res.end(body);
  } catch {
    res.writeHead(404);
    res.end('not found');
  }
});
await new Promise((resolve) => server.listen(0, resolve));

const browser = await chromium.launch(chromiumLaunchOptions());
const page = await browser.newPage({ viewport: { width: 1000, height: 560 } });
const errors = [];
page.on('pageerror', (e) => errors.push(String(e)));

// The parameter cells of the rows on screen, newest first, as the tab shows them.
const shown = () => page.$$eval('.rows .row', (rows) => rows.map((r) => ({
  hex: r.querySelector('.hex')?.textContent ?? '', parameter: r.querySelector('.parameter')?.textContent ?? '',
})));
const render = () => page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
// The log's own toolbar: the learn chips above it have a Clear of their own.
const button = (name) => page.locator('.midi-monitor .toolbar').getByRole('button', { name, exact: true });

let failed = false;
try {
  await page.goto(`http://127.0.0.1:${server.address().port}/monitorNames.html`);
  await page.waitForFunction(() => !!window.__monitor, null, { timeout: 20000 });

  // Named at all: the JP-08's Lower cutoff, on the channel the role gives the Lower part.
  await page.evaluate(() => {
    window.__monitor.map('synth', window.__monitor.ids.jp08, { channel: 5, lowerChannel: 6 });
    window.__monitor.receive('synth', ['B5 4A 40']);
  });
  await render();
  let rows = await shown();
  assert.match(rows[0].parameter, /cutoff/i, `a Lower cutoff is named: ${JSON.stringify(rows[0])}`);
  const lowerName = rows[0].parameter;

  // Named by the mapping it arrived under: paused, a message comes, the Lower part moves channel.
  await button('Clear').click();
  await page.evaluate(() => window.__monitor.clearLog());
  await button('Pause').click();
  await page.evaluate(() => window.__monitor.receive('synth', ['B5 4A 40']));
  await render();
  await page.evaluate(() => window.__monitor.map('synth', window.__monitor.ids.jp08, { channel: 5, lowerChannel: 7 }));
  await render();
  await button('Resume').click();
  await render();
  rows = await shown();
  assert.equal(rows[0]?.parameter, lowerName, 'a message keeps the name it arrived with');

  // An NRPN whose selectors arrive while paused and then leave the window before Resume.
  await page.evaluate(() => window.__monitor.map('synth', window.__monitor.ids.hydrasynth));
  await button('Clear').click();
  await page.evaluate(() => window.__monitor.clearLog());
  await button('Pause').click();
  await page.evaluate(() => window.__monitor.receive('synth', ['B0 63 41', 'B0 62 04']));
  await render();
  await page.evaluate(() => window.__monitor.receive('synth', [...Array(498).fill('B0 01 00'), 'B0 06 00', 'B0 26 40']));
  await render();
  await button('Resume').click();
  await render();
  rows = await shown();
  const dataEntry = rows.filter((r) => /^B0 (06|26)/.test(r.hex));
  assert.equal(dataEntry.length, 2, `both Data Entry rows are on screen: ${JSON.stringify(rows.slice(0, 3))}`);
  for (const row of dataEntry) assert.match(row.parameter, /\S/, `Data Entry ${row.hex} is named after Resume`);
  assert.match(dataEntry[0].parameter, /64/, `the fine half gives the whole value: ${dataEntry[0].parameter}`);

  // The same, unpaused, to be sure the check reads what the unpaused tab shows.
  await button('Clear').click();
  await page.evaluate(() => window.__monitor.clearLog());
  await page.evaluate(() => window.__monitor.receive('synth', ['B0 63 41', 'B0 62 04', 'B0 06 00', 'B0 26 40']));
  await render();
  const unpaused = (await shown()).filter((r) => /^B0 (06|26)/.test(r.hex)).map((r) => r.parameter);
  assert.deepEqual(dataEntry.map((r) => r.parameter), unpaused, 'paused and unpaused name alike');

  assert.deepEqual(errors, []);
  console.log('monitorNames: ok');
} catch (error) {
  failed = true;
  console.error(error);
} finally {
  await browser.close();
  server.close();
}
process.exit(failed ? 1 : 0);
