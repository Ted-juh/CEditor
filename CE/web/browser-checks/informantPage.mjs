// Exercise INFOrmant's production bundle independently of the editor's dev server.
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright-core';
import { build } from 'vite';
import { chromiumLaunchOptions } from './chromiumLaunch.mjs';

const path = relative => fileURLToPath(new URL(relative, import.meta.url));
await build({ configFile: path('../vite.informant.config.js'), logLevel: 'warn' });

const browser = await chromium.launch(chromiumLaunchOptions());
try {
  const page = await browser.newPage();
  page.setDefaultTimeout(5000);
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  await page.route('http://informant.test/**', route => {
    const { pathname } = new URL(route.request().url());
    return route.fulfill({ path: path(`../dist-informant${pathname}`) });
  });
  await page.addInitScript(() => {
    Object.defineProperty(navigator, 'clipboard', {
      configurable: true, value: { writeText: async text => { window.copied = text; } },
    });
    const ports = ['A', 'B'].map((name, i) => ({
      displayName: name, portName: name, deviceName: '', handle: name,
      id: i + 1, open: true, present: true, wanted: true,
    }));
    let saved;
    const patches = new Map();
    window.sent = [];
    window.connect = (open, pendingSends = 0, sendError = '') => window.informantState({
      ...state(), pendingSends, sendError, outputs: [{ handle: '3', displayName: 'Keys', chosen: true, open }],
    });
    const state = (error = '') => structuredClone({ apis: [], ports, error });
    window.informant_call = async (command, args) => {
      if (command === 'pageReady') return state();
      if (command === 'stashList') return { names: [...patches.keys()] };
      if (command === 'stashSave') {
        if (patches.has(args.name)) return { error: 'Choose another name' };
        patches.set(args.name, args.capture === 17 ? [240, 65, 2, 247] : args.bytes);
        return { ok: true };
      }
      if (command === 'stashSend') {
        if (Object.keys(args).join() !== 'name') throw new Error('Expected a name only');
        window.sent.push(patches.get(args.name));
        return { ok: true };
      }
      if (command === 'stashDelete') { patches.delete(args.name); return { ok: true }; }
      if (command === 'readProfile') return saved;
      if (command !== 'setPortProfile') throw new Error(command);
      const port = ports.find(p => p.displayName === args.displayName);
      if (args.text === '') {
        delete port.profile;
        saved = undefined;
      } else {
        if (saved?.fileName === args.fileName && saved.text !== args.text)
          return state('That profile name is in use.');
        saved = { fileName: args.fileName, text: args.text };
        port.profile = { fileName: args.fileName };
      }
      return state();
    };
  });
  await page.goto('http://informant.test/informant.html');
  const stash = page.getByRole('region', { name: 'Stash' });
  await stash.getByText(/Use Stash/).waitFor();
  await page.evaluate(() => window.informantReceive({ messages: [
    { port: 1, t: 1, hex: 'F0 41 00 F7', length: 4 },
    { port: 1, t: 2, hex: 'F0 41 02', length: 5000, capture: 17 },
    { port: 1, t: 3, hex: 'F0 41 03', length: 5000 },
  ] }));
  const buttons = page.getByRole('button', { name: 'Stash', exact: true });
  assert.ok(await buttons.nth(2).isDisabled());
  const field = stash.getByRole('textbox');
  const save = stash.getByText('Save .syx');
  await buttons.first().click();
  await field.fill('Bass');
  await save.click();
  await stash.getByText('Saved Bass.syx').waitFor();
  const send = stash.getByRole('button', { name: 'Send' });
  assert.ok(await send.first().isDisabled());
  await buttons.nth(1).click();
  await field.fill('Bass');
  await save.click();
  await stash.getByRole('alert').waitFor();
  await field.fill('Pad');
  await save.click();
  await stash.getByText('Saved Pad.syx').waitFor();
  await page.evaluate(() => window.connect(true));
  await send.first().click();
  await stash.getByText('Sending Bass…').waitFor();
  await page.evaluate(() => window.connect(true, 1));
  assert.ok(await send.nth(1).isDisabled());
  await page.evaluate(() => window.connect(true, 0, 'Driver refused the message'));
  await page.getByText('Driver refused the message').waitFor();
  await send.nth(1).click();
  await stash.getByText('Sending Pad…').waitFor();
  await page.evaluate(() => window.connect(true));
  await stash.getByText('Sending Pad…').waitFor({ state: 'hidden' });
  assert.equal(await page.getByText('Driver refused the message').count(), 0);
  assert.deepEqual(await page.evaluate(() => window.sent), [[240, 65, 0, 247], [240, 65, 2, 247]]);
  await stash.getByText('Delete', { exact: true }).first().click();
  await stash.getByText('Confirm delete').click();
  await stash.getByText('Deleted Bass').waitFor();
  assert.equal(await send.count(), 1);
  await page.getByRole('button', { name: 'Clear' }).click();
  const inputs = page.getByTestId('ports').locator('li');
  const a = inputs.nth(0);
  const b = inputs.nth(1);
  async function choose(row, profile) {
    await row.locator('input[type=file]').setInputFiles({
      name: 'keys.json', mimeType: 'application/json',
      buffer: await readFile(path(`../../profiles/test/${profile}.mo-device.json`)),
    });
  }
  await choose(a, 'korg-minilogue-xd');
  await a.getByText('Korg minilogue xd', { exact: true }).waitFor();
  await choose(b, 'behringer-pro-800');
  await page.getByRole('alert').filter({ hasText: 'That profile name is in use.' }).waitFor();
  assert.equal((await a.locator('.profile-name').innerText()).trim(), 'Korg minilogue xd');
  assert.equal(await b.locator('.profile-name').count(), 0);

  // One batch per CC. The failed choice must leave A's decoder intact too.
  for (const hex of ['B0 63 00', 'B0 62 14', 'B0 3F 07', 'B0 06 0A']) {
    await page.evaluate(hex => window.informantReceive({ messages: [{ port: 1, t: 1, hex, length: 3 }] }), hex);
  }
  const parameters = page.getByTestId('messages').locator('.parameter');
  await parameters.nth(3).waitFor();
  assert.equal(await parameters.nth(3).innerText(), 'MULTI SHAPE NOISE = 87');
  const copy = page.getByRole('button', { name: 'Copy', exact: true });
  const find = page.getByRole('searchbox');
  await find.fill('shape noise');
  await copy.click();
  assert.match(await page.evaluate(() => window.copied), /MULTI SHAPE NOISE = 87  B0 06 0A$/);
  await find.fill('');
  await a.getByRole('button', { name: 'Forget' }).click();
  await a.locator('input[type=file]').waitFor({ state: 'attached' });
  assert.equal(await inputs.locator('.profile-name').count(), 0);
  const clear = page.getByRole('button', { name: 'Clear' });
  const list = page.getByTestId('messages');
  await clear.click();
  const burst = count => page.evaluate(count => window.informantReceive({
    messages: Array.from({ length: count }, (_, i) => ({
      port: i % 2 + 1, t: 1000 + i, hex: i % 2 ? 'B0 4A 22' : 'B0 4A 11', length: 3,
    })),
  }), count);
  await burst(1000);
  await list.getByText('1.999 s').waitFor();
  assert.ok(await list.locator('.row').count() < 70);
  await list.evaluate(el => { el.scrollTop = 2200; });
  await list.getByText('1.100 s').waitFor();
  await burst(10);
  await page.getByText('1010 messages', { exact: true }).waitFor();
  assert.equal(await list.evaluate(el => el.scrollTop), 2200);
  await page.getByRole('button', { name: 'Pause' }).click();
  await burst(5);
  await page.getByText('5 arrived while paused (not kept)').waitFor();
  await page.getByRole('button', { name: 'Resume' }).click();
  await find.fill('B0 4A 11');
  await copy.click();
  const lines = await page.evaluate(() => window.copied.split('\n'));
  assert.equal(lines.length, 505);
  assert.ok(lines.every(line => line.includes('  A  ') && line.endsWith('B0 4A 11')));
  assert.match(lines[0], /^1\.000 s/);
  assert.match(lines[499], /^1\.998 s/);
  await find.fill('no matches');
  await list.getByText('No matching messages.').waitFor();
  assert.ok(await copy.isDisabled());
  await find.fill('');
  await clear.click();
  assert.equal(await list.locator('.row').count(), 0);
  assert.ok(await copy.isDisabled());
  await burst(5001);
  await list.getByText('6.000 s').waitFor();
  await page.getByText('5000 messages', { exact: true }).waitFor();
  await list.evaluate(el => { el.scrollTop = 0; });
  await list.getByText('1.001 s').waitFor();

  // Local WebViews may have only the selection-based clipboard.
  await clear.click();
  await page.evaluate(() => {
    delete navigator.clipboard;
    document.execCommand = command => {
      if (command !== 'copy') return false;
      window.copied = document.activeElement.value;
      return true;
    };
    window.informantReceive({ dropped: 2, messages: [{ port: 2, t: 20, hex: 'F0 41', length: 8 }] });
  });
  await page.getByText(/2 dropped/).waitFor();
  await copy.click();
  assert.match(await page.evaluate(() => window.copied), /F0 41 …$/);
  assert.equal(await page.locator('textarea').count(), 0);
  await page.evaluate(() => { document.execCommand = () => false; });
  await copy.click();
  await page.getByText('Copy failed').waitFor();
  await clear.click();
  assert.equal(await page.getByText(/2 dropped/).count(), 0);
  assert.deepEqual(errors, []);
} finally {
  await browser.close();
}
