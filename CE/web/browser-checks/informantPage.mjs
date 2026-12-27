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
    const ports = ['A', 'B'].map((name, i) => ({
      displayName: name, portName: name, deviceName: '', handle: name,
      id: i + 1, open: true, present: true, wanted: true,
    }));
    let saved;
    const state = (error = '') => structuredClone({ apis: [], ports, error });
    window.informant_call = async (command, args) => {
      if (command === 'pageReady') return state();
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
  const inputs = page.getByTestId('ports').locator('li');
  const a = inputs.nth(0);
  const b = inputs.nth(1);
  async function choose(row, profile) {
    await row.locator('input[type=file]').setInputFiles({
      name: 'keys.json', mimeType: 'application/json',
      buffer: await readFile(path(`../../profiles/test/${profile}.ceditor-device.json`)),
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
  await a.getByRole('button', { name: 'Forget' }).click();
  await a.locator('input[type=file]').waitFor({ state: 'attached' });
  assert.equal(await inputs.locator('.profile-name').count(), 0);
  assert.deepEqual(errors, []);
} finally {
  await browser.close();
}
