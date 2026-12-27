// INFOrmant's output and MIDI thru on its production bundle: an output picked, a test note sent,
// an input ticked "Thru", a refusal shown under the picker, and None picked again.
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
  await page.addInitScript(profileText => {
    const ports = [{ displayName: 'loopMIDI Port', portName: 'loopMIDI Port', deviceName: '', handle: 'in1',
                     profile: { fileName: 'keys.json' }, id: 1, open: true, present: true, wanted: true, thru: false }];
    const outputs = [
      { displayName: 'Synth', label: 'Synth', portName: 'Synth', deviceName: '', handle: 'o1', present: true, chosen: false, open: false, error: '' },
      { displayName: 'Busy', label: 'Busy', portName: 'Busy', deviceName: '', handle: 'o2', present: true, chosen: false, open: false, error: '' },
      { displayName: 'loopMIDI Port', label: 'loopMIDI Port', portName: 'loopMIDI Port', deviceName: '', handle: 'o3', present: true, chosen: false, open: false, error: '' },
    ];
    // As Main.cpp's loopWarning: an input passed on to an output of the same name.
    const warning = () => (ports[0].thru && outputs.some(o => o.chosen && o.displayName === ports[0].displayName))
      ? '"loopMIDI Port" is passed on to an output with the same name.' : '';
    window.calls = [];
    window.wire = [];
    let testTicket;
    const write = bytes => window.wire.push([outputs.find(o => o.open)?.handle, bytes]);
    const state = (error = '') => structuredClone({ apis: [], ports, outputs, error, thruSent: 0, thruFailed: 0 });
    window.informant_call = async (command, args) => {
      window.calls.push([command, structuredClone(args)]);
      if (command === 'readProfile') return { text: profileText };
      if (command === 'pageReady' || command === 'getState') return state();
      if (command === 'testNote') {
        write([0x90, 60, 100]);
        testTicket = args.ticket;
        return { ok: true };
      }
      if (command === 'setOutput') {
        // The native close releases any sounding test note before it changes the port.
        if (testTicket) {
          write([0x80, 60, 0]);
          window.informantSent({ ticket: testTicket, error: '' });
          testTicket = null;
        }
        for (const o of outputs) { o.chosen = false; o.open = false; o.error = ''; }
        if (args.none) return state();
        const o = outputs.find(x => x.handle === args.handle);
        o.chosen = true;
        if (o.displayName === 'Busy') { o.error = 'Another program is using it.'; return state(o.error); }
        o.open = true;
        return { ...state(), warning: warning() };
      }
      if (command === 'setThru') { ports[0].thru = args.on; return { ...state(), warning: args.on ? warning() : '' }; }
      if (command === 'sendTracked') {
        window.complete = (error = '', sentAt = 0) => window.informantSent({ ticket: args.ticket, error, sentAt });
        if (!window.hold) window.complete();
        return { ok: true };
      }
      if (command === 'send') { write(args.bytes); return { ok: true }; }
      throw new Error(command);
    };
  }, await readFile(path('../../profiles/test/behringer-deepmind-12.mo-device.json'), 'utf8'));
  await page.goto('http://informant.test/informant.html');
  const panel = page.getByTestId('output');
  const picker = panel.getByRole('combobox', { name: 'MIDI output' });
  await picker.waitFor();
  await panel.getByText(/Nothing is sent/).waitFor();
  const input = page.getByTestId('ports').locator('li').first();
  assert.equal(await input.getByText('Thru').count(), 0, 'no Thru without an output');

  await picker.selectOption({ label: 'Synth' });
  await panel.getByText('open', { exact: true }).waitFor();
  await panel.getByRole('button', { name: 'Send a test note' }).click();
  await page.waitForFunction(() => window.wire.length === 1);
  await picker.selectOption({ label: 'loopMIDI Port' });
  await page.waitForFunction(() => window.wire.length >= 2);
  await page.waitForTimeout(350); // Catch a late page timer sending the release to o3.
  assert.deepEqual(await page.evaluate(() => window.wire), [
    ['o1', [0x90, 60, 100]], ['o1', [0x80, 60, 0]],
  ]);
  await picker.selectOption({ label: 'Synth' });

  const query = page.getByRole('region', { name: 'Interrogate' });
  const who = query.getByRole('button', { name: 'Who is there?' });
  await who.click();
  assert.deepEqual(await page.evaluate(() => window.calls.at(-1)[1].bytes), [240, 126, 127, 6, 1, 247]);
  await page.evaluate(() => window.informantReceive({ messages: [
    { port: 1, hex: 'F0 7E 10 06 02 41 41 02 00 00 00 03 00 00 F7', length: 15, t: 1 },
    { port: 1, hex: 'F0 7E 01 06 02 00 00 0E 1D 00 00 00 01 00 00 00 F7', length: 17, t: 2 },
    { port: 9, hex: 'F0 7E 00 06 02 42 51 01 00 00 01 02 03 04 F7', length: 15, t: 3 },
  ] }));
  await query.getByText(/loopMIDI Port · Roland .*family 321/).waitFor();
  await query.getByText(/Alesis .*family 29/).waitFor();
  assert.equal(await query.getByText(/Korg · device/).count(), 0);
  const patch = query.getByRole('button', { name: 'Ask for the current patch' });
  async function checkPatch(id, source) {
    await patch.click();
    await query.getByText(`device ID ${id}, from ${source}`).waitFor();
    assert.deepEqual(await page.evaluate(() => window.calls.at(-1)),
      ['send', { bytes: [240, 0, 32, 50, 32, id, 3, 247] }]);
  }
  await checkPatch(0, 'the profile default');
  const deepMind = { port: 1, hex: 'F0 7E 03 06 02 00 20 32 01 00 00 00 01 00 00 00 F7', length: 17, t: 4 };
  await page.evaluate(() => { window.hold = true; });
  await who.click();
  await query.getByText('Waiting for the output…').waitFor();
  await page.evaluate(() => window.informantSent({ ticket: 1, error: '' }));
  await page.evaluate(reply => window.informantReceive({ messages: [{ ...reply, t: 1 }] }), deepMind);
  await page.waitForTimeout(2200); // backlog longer than the entire previous reply window
  assert.equal(await who.isDisabled(), true);
  await page.evaluate(reply => {
    window.informantReceive({ messages: [reply] }); // Fast reply before completion reaches the page.
    window.complete('', 3);
    window.informantReceive({ messages: [{ ...reply, t: 2 }] }); // Old batch delivered late.
  }, deepMind);
  await query.getByText('Listening for two seconds…').waitFor();
  await checkPatch(3, 'its reply');
  await checkPatch(3, 'its reply');
  await who.click();
  await query.getByText('Waiting for the output…').waitFor();
  await page.evaluate(() => { window.complete('Output changed'); window.hold = false; });
  await query.getByRole('alert').filter({ hasText: 'Output changed' }).waitFor();
  await who.click();
  await query.getByText('No identity reply in two seconds.').waitFor();
  await page.evaluate(() => window.informantReceive({ messages: [
    { port: 1, hex: 'F0 7E 10 06 02 41 41 02 00 00 00 03 00 00 F7', length: 15, t: 4 },
  ] }));
  assert.equal(await query.getByText(/Roland/).count(), 0);

  await checkPatch(0, 'the profile default');
  await who.click();
  await page.evaluate(reply => {
    window.informantReceive({ messages: [reply] });
    window.informantReceive({ messages: [reply] });
  }, deepMind);
  await checkPatch(0, 'the profile default');

  const thru = input.getByRole('checkbox', { name: 'Thru' });
  await thru.check();
  await page.waitForFunction(() => window.calls.some(c => c[0] === 'setThru' && c[1].on === true));
  assert.equal(await thru.isChecked(), true);
  const asked = await page.evaluate(() => window.calls.find(c => c[0] === 'setThru')[1]);
  assert.deepEqual(asked, { displayName: 'loopMIDI Port', portName: 'loopMIDI Port', deviceName: '', on: true });

  assert.equal(await page.locator('.notice').count(), 0, 'no warning when the names differ');

  // Thru on, then an output with the input's name: a warning at the top, and the output still opens.
  await picker.selectOption({ label: 'loopMIDI Port' });
  await page.locator('.notice').filter({ hasText: 'passed on to an output with the same name' }).waitFor();
  await panel.getByText('open', { exact: true }).waitFor();
  await picker.selectOption({ label: 'Synth' });
  await page.locator('.notice').filter({ hasText: 'same name' }).waitFor({ state: 'detached' });

  await picker.selectOption({ label: 'Busy' });
  await panel.getByRole('alert').filter({ hasText: 'Another program is using it.' }).waitFor();
  assert.equal(await page.locator('.notice').filter({ hasText: 'Another program' }).count(), 0,
    'the refusal shows under the picker, not at the top');
  assert.equal(await panel.getByRole('button', { name: 'Send a test note' }).count(), 0);

  await picker.selectOption({ label: 'None' });
  await panel.getByText(/Nothing is sent/).waitFor();
  assert.deepEqual(await page.evaluate(() => window.calls.at(-1)), ['setOutput', { none: true }]);
  assert.ok(await who.isDisabled());
  assert.deepEqual(errors, []);
  console.log('informantOutput: all checks passed');
} finally {
  await browser.close();
}
