/**
 * What a script says to and asks of the person at the panel, in the real Player.
 *
 * ce.ui.notify, status, dialog, prompt and choose are drawn by the editor's shell, which the
 * plug-in does not have. Until the Player mounted them itself a script's message went nowhere, and
 * its first question opened where nobody could see it, never answered, and held off every later
 * one. On the playerInbound harness's faked bridge, with the 'ui' panel: a script that notifies
 * and sets a status as the panel opens, and asks each question on a shortcut.
 *
 *   says       the notification is on screen and a click dismisses it; the status lies along the
 *              foot of the window and takes no clicks
 *   dialog     Ctrl+M asks with buttons; the button clicked is the answer
 *   prompt     Ctrl+K asks for text, with the field focused; what is typed and Enter is the answer
 *   choose     Ctrl+L offers a list; the row picked and OK is the answer
 *   dismissed  Escape answers with nothing, and the next question still opens
 *
 * Run by `npm run test:browser` (after the scenery build, as playerInbound is).
 */
import { chromium } from 'playwright-core';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '../dist-scenery');
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.png': 'image/png', '.wasm': 'application/wasm' };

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

const executablePath = process.env.CHROMIUM_PATH ?? '/opt/pw-browsers/chromium-1194/chrome-linux/chrome';
const browser = await chromium.launch({ executablePath });
const page = await browser.newPage({ viewport: { width: 900, height: 700 } });
const errors = [];
page.on('pageerror', (e) => errors.push(String(e)));

const trace = () => page.evaluate(() => window.__player.trace());
async function until(check, what) {
  for (let n = 0; n < 100; n += 1) {
    if (await check()) return;
    await new Promise((r) => setTimeout(r, 50));
  }
  assert.fail(`${what}\n${(await trace()).join('\n')}`);
}
const count = async (line) => (await trace()).filter((l) => l === line).length;
const said = async (line) => (await count(line)) > 0;

const text = () => page.evaluate(() => document.body.innerText);
const dialog = () => page.locator('[role="dialog"]');
const ask = async (key) => {
  // The keys belong to the panel once something on it has been pressed.
  await page.locator('[data-control-id="pressure"]').click();
  await page.keyboard.press(key);
  await dialog().waitFor({ timeout: 5000 });
};
const closed = () => until(async () => (await dialog().count()) === 0, 'the dialog closed');

let failed = false;
try {
  await page.goto(`http://127.0.0.1:${server.address().port}/playerInbound.html`);
  await page.waitForFunction(() => !!window.__player, null, { timeout: 20000 });
  await page.evaluate(() => window.__player.load('ui'));
  await until(() => said('UI READY'), 'the script ran');

  // says: the message and the status are where somebody can read them.
  const toast = page.locator('.script-toasts .toast');
  await toast.waitFor({ timeout: 5000 });
  assert.equal((await toast.textContent()).trim(), 'Patch sent');
  const status = page.locator('.script-status');
  assert.equal((await status.textContent()).trim(), 'Connected to GAIA');
  const where = await status.boundingBox();
  assert.ok(Math.abs(where.y + where.height - 700) < 2 && where.width > 800, 'the status lies along the foot of the window');
  assert.equal(await status.evaluate((el) => getComputedStyle(el).pointerEvents), 'none', 'and takes no clicks');
  await toast.click();
  await until(async () => (await toast.count()) === 0, 'a click dismissed the notification');
  console.log('PASS says');

  // dialog: buttons, and the one clicked is the answer.
  await ask('Control+m');
  assert.match(await dialog().innerText(), /Overwrite patch\?[\s\S]*A11 is not empty\./);
  assert.ok(await said('DIALOG true'), 'the call says it opened');
  assert.equal(await count('ANSWER Overwrite'), 0, 'nothing is answered until somebody answers');
  await dialog().getByRole('button', { name: 'Overwrite', exact: true }).click();
  await closed();
  await until(() => said('ANSWER Overwrite'), 'the button clicked is the answer');
  console.log('PASS dialog');

  // prompt: the field has the focus, and what is typed is the answer.
  await ask('Control+k');
  const field = dialog().locator('.dialog-input');
  assert.equal(await field.inputValue(), 'Init');
  assert.ok(await field.evaluate((el) => el === document.activeElement), 'the field is focused, with nothing to click first');
  await page.keyboard.type('Warm Pad');
  await page.keyboard.press('Enter');
  await closed();
  await until(() => said('NAMED Warm Pad'), 'the text typed is the answer');
  console.log('PASS prompt');

  // choose: a list, and the row picked is the answer.
  await ask('Control+l');
  await dialog().getByRole('option', { name: 'B', exact: true }).click();
  await dialog().getByRole('button', { name: 'OK', exact: true }).click();
  await closed();
  await until(() => said('CHOSE B'), 'the row picked is the answer');
  console.log('PASS choose');

  // dismissed: Escape answers with nothing, and the next question is not held off.
  await ask('Control+k');
  await page.keyboard.press('Escape');
  await closed();
  await until(() => said('NAMED undefined'), 'Escape answered with nothing');
  await ask('Control+l');
  assert.equal(await count('CHOOSE true'), 2, 'the question after it opened');
  await page.mouse.click(5, 5);
  await closed();
  await until(() => said('CHOSE undefined'), 'a click outside answered with nothing');
  console.log('PASS dismissed');

  assert.deepEqual(errors, [], `page errors:\n${errors.join('\n')}`);
} catch (error) {
  failed = true;
  console.error(String(error?.stack ?? error));
} finally {
  await browser.close();
  server.close();
}
if (failed) process.exit(1);
console.log('playerUi: all checks passed');
