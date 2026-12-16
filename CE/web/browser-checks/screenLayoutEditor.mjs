// The Controller's Screen tab in a real browser: a control page's screen laid out by hand.
// Widgets are added from the strip, dragged, sized by their handles and by the keys, snapped
// to each other, given another control and another look, and removed; a parameter dropped on
// the screen is assigned; an envelope, a pad, a meter and a line are added and set; a player
// has no such tab. The canvas under the handles runs the
// keyboard's own page program, and is read back as pixels.
import { createServer } from 'vite';
import { chromium } from 'playwright-core';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { chromiumLaunchOptions, DEV_SERVER_FIRST_LOAD_MS } from './chromiumLaunch.mjs';

const SHOTS = process.env.SCREEN_LAYOUT_SHOTS ?? '';      // a folder: keep pictures of each stage
const server = await createServer({
  configFile: fileURLToPath(new URL('../vite.config.js', import.meta.url)),
  root: fileURLToPath(new URL('..', import.meta.url)),
  cacheDir: fileURLToPath(new URL('../node_modules/.vite-screen-layout-check', import.meta.url)),
  optimizeDeps: { entries: ['host.html'] },
  server: { host: '127.0.0.1', port: 18793, strictPort: true },
  logLevel: 'error',
});
await server.listen();
const browser = await chromium.launch(chromiumLaunchOptions({ channel: 'msedge' }));

try {
  const page = await browser.newPage({ viewport: { width: 1500, height: 1200 }, deviceScaleFactor: SHOTS ? 2 : 1 });
  page.setDefaultTimeout(20000);
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await page.goto(`http://127.0.0.1:${server.httpServer.address().port}/host.html`, { timeout: DEV_SERVER_FIRST_LOAD_MS });
  await page.getByRole('button', { name: 'Controller', exact: true }).click();
  const shot = async (name) => { if (SHOTS) await page.getByTestId('host-surface-panel').screenshot({ path: `${SHOTS}/${name}.png` }); };

  const layout = () => page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    return state.rack.pages[0]?.screenLayout ?? null;
  });
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.addControlPage();
  });
  await page.getByTestId('surface-region-screen').click();
  const editor = page.getByTestId('screen-layout-editor');
  await editor.waitFor();
  const widgets = async () => (await layout())?.widgets ?? [];
  const place = async (index) => { const w = (await widgets())[index]; return w ? [w.x, w.y, w.w, w.h] : null; };
  const settled = (expected, index) => page.waitForFunction(async ([expected, index]) => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    const w = state.rack.pages[0]?.screenLayout?.widgets?.[index];
    return !!w && [w.x, w.y, w.w, w.h].join() === expected.join();
  }, [expected, index]).catch(async () => assert.deepEqual(await place(index), expected));
  const count = (text) => page.waitForFunction((text) => document.querySelector('[data-testid=screen-count]')?.innerText === text, text);
  const stage = editor.locator('[data-screen-stage]');
  // A point of the 480 x 272 screen, on the page.
  const at = async (x, y) => { const box = await stage.boundingBox(); return [box.x + (x * box.width) / 480, box.y + (y * box.height) / 272]; };
  const drag = async (from, to, { hold } = {}) => {
    await page.mouse.move(...await at(...from));
    await page.mouse.down();
    const steps = 6;
    for (let i = 1; i <= steps; i++)
      await page.mouse.move(...await at(from[0] + ((to[0] - from[0]) * i) / steps, from[1] + ((to[1] - from[1]) * i) / steps));
    if (hold) await hold();
    await page.mouse.up();
  };

  // A page with no layout is the standard screen, and says how to give it one.
  await editor.getByTestId('screen-standard-note').waitFor();
  assert.equal(await layout(), null);
  const box = await stage.boundingBox();
  assert.ok(box.width >= 600 && Math.abs(box.width / box.height - 480 / 272) < 0.02, `the screen is drawn large, in its own shape (${box.width} x ${box.height})`);
  assert.equal(await editor.getByRole('button', { name: 'What is assigned' }).isDisabled(), true, 'nothing is assigned yet');
  await shot('1-standard');

  // A starting point is a whole layout; the standard screen takes it away again.
  await editor.getByRole('button', { name: 'Eight dials' }).click();
  await count('9 of 24');
  assert.equal(await editor.getByTestId('screen-standard-note').count(), 0);
  assert.deepEqual((await widgets()).map((w) => w.kind), ['label', ...Array(8).fill('dial')]);
  await shot('2-eight-dials');
  await editor.getByTestId('screen-standard').click();
  await count('0 of 24');
  assert.equal(await layout(), null);

  // From the strip: a click puts a widget where there is room, on the next free control.
  await editor.getByTestId('screen-start').selectOption('title');
  await count('1 of 24');
  await editor.getByTestId('screen-add-dial').click();
  await count('2 of 24');
  assert.deepEqual((await widgets())[1], { kind: 'dial', x: 8, y: 28, w: 80, h: 80, control: { kind: 'encoder', index: 0 } });
  const first = editor.getByTestId('screen-widget-1');
  assert.equal(await first.getAttribute('aria-pressed'), 'true', 'a new widget is the one selected');
  assert.equal(await page.getByTestId('surface-control-inspector').getByText('Encoder 1').count() > 0, true,
    'and its control is the one the Assignment panel shows');

  // Dragged, it moves on the grid; by a corner, it is sized.
  await drag([48, 68], [148, 128]);
  await settled([108, 88, 80, 80], 1);
  await drag([188, 168], [228, 188]);
  await settled([108, 88, 120, 100], 1);
  // From the keys: an arrow moves it one grid step, Shift and an arrow sizes it.
  await first.focus();
  await page.keyboard.press('ArrowRight');
  await settled([112, 88, 120, 100], 1);
  await page.keyboard.press('Shift+ArrowUp');
  await settled([112, 88, 120, 96], 1);

  // A second dial, dragged near the first: a guide shows and its top is pulled level.
  await editor.getByTestId('screen-add-dial').click();
  await count('3 of 24');
  assert.deepEqual((await widgets())[2].control, { kind: 'encoder', index: 1 });
  const second = await place(2);
  let guidesSeen = 0;
  await drag([second[0] + 40, second[1] + 40], [300 + 40, 91 + 40], { hold: async () => { guidesSeen = await editor.locator('.guide').count(); } });
  await settled([300, 88, 80, 80], 2);
  assert.ok(guidesSeen >= 1, 'the line it is pulled to is drawn while it is held');
  assert.equal(await editor.locator('.guide').count(), 0, 'and gone when it is let go');
  await shot('3-two-dials');

  // The selected widget's control, look and name.
  const inspector = editor.getByTestId('screen-widget-inspector');
  await inspector.getByTestId('screen-widget-control').selectOption('fader/2');
  await page.waitForFunction(async () => (await (async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    return state.rack.pages[0].screenLayout.widgets[2].control;
  })()).kind === 'fader');
  await inspector.getByTestId('screen-look-bar').click();
  await inspector.getByTestId('screen-widget-text').fill('Sustain');
  await inspector.getByTestId('screen-widget-text').press('Enter');
  await page.waitForFunction(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    return state.rack.pages[0].screenLayout.widgets[2].text === 'Sustain';
  });
  assert.deepEqual((await widgets())[2], { kind: 'bar', x: 300, y: 88, w: 80, h: 80, control: { kind: 'fader', index: 2 }, text: 'Sustain' });

  // Dragged from the strip, a widget lands where it is let go.
  const valueButton = await editor.getByTestId('screen-add-value').boundingBox();
  await page.mouse.move(valueButton.x + valueButton.width / 2, valueButton.y + valueButton.height / 2);
  await page.mouse.down();
  await page.mouse.move(...await at(200, 120));
  await page.mouse.move(...await at(400, 220));
  assert.equal(await page.locator('.placing').count(), 1, 'an outline follows the pointer');
  await page.mouse.up();
  await count('4 of 24');
  await settled([352, 196, 96, 48], 3);
  assert.equal(await page.locator('.placing').count(), 0);

  // A parameter dropped on a widget is assigned to its control; on an empty place, it makes a
  // dial there on a control with nothing assigned.
  const slotOf = (kind, index) => page.evaluate(async ([kind, index]) => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    const slot = state.rack.pages[0].slots.find((s) => s.kind === kind && s.index === index);
    return slot?.assigned ? slot.parameterId ?? slot.displayName ?? true : null;
  }, [kind, index]);
  await page.getByTestId('surface-param').filter({ hasText: 'Cutoff' }).dragTo(first);
  await page.waitForFunction(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    return state.rack.pages[0].slots.some((s) => (s.kind ?? 'encoder') === 'encoder' && (s.index ?? 0) === 0 && s.assigned);
  });
  assert.ok(await slotOf('encoder', 0), 'the dial\'s encoder has the parameter');
  await page.getByTestId('surface-param').filter({ hasText: 'Drive' }).dragTo(stage, { targetPosition: { x: (60 * box.width) / 480, y: (230 * box.height) / 272 } });
  await count('5 of 24');
  const made = (await widgets())[4];
  assert.deepEqual([made.kind, made.control], ['dial', { kind: 'encoder', index: 2 }],
    'a new dial, on the first encoder that is not on the screen and has nothing on it');
  await page.waitForFunction(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    return state.rack.pages[0].slots.some((s) => (s.kind ?? 'encoder') === 'encoder' && s.index === 2 && s.assigned);
  });
  assert.equal(await editor.getByRole('button', { name: /Encoder 1 as a dial: .*Cutoff/ }).count(), 1, 'a widget says what it shows');

  // What is under the handles is the keyboard's own drawing of the layout: the assigned dial is
  // lit where the layout has it.
  await page.waitForFunction(() => {
    const c = document.querySelector('[data-testid=screen-layout-canvas]');
    const { data } = c.getContext('2d').getImageData(112, 88, 120, 96);
    let lit = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i] + data[i + 1] + data[i + 2] > 200) lit += 1;
    return lit > 150;
  });
  assert.equal(await editor.getByTestId('screen-layout-failure').count(), 0);
  await shot('4-assigned');

  // The same layout is what the screen card shows, and Delete removes a widget.
  await first.focus();
  await page.keyboard.press('Delete');
  await count('4 of 24');
  assert.deepEqual((await widgets()).map((w) => w.kind), ['label', 'bar', 'value', 'dial']);

  // Step three's widgets come from the same strip. An envelope takes four faders in a row for
  // its stages, a pad a pad, a meter the master, and a line nothing.
  for (const kind of ['envelope', 'pad', 'meter', 'divider']) await editor.getByTestId(`screen-add-${kind}`).click();
  await count('8 of 24');
  const added = (await widgets()).slice(4);
  assert.deepEqual(added.map((w) => w.kind), ['envelope', 'pad', 'meter', 'divider']);
  assert.ok(added[0].controls.length === 4 && added[0].controls.every((c) => c?.kind === 'fader'), 'four faders, one a stage');
  assert.deepEqual(added[0].controls.map((c) => c.index), [0, 1, 3, 4], 'the first four the bar has not got');
  assert.ok(['pad', 'button'].includes(added[1].control?.kind), 'a pad tile is the face of a pad');
  assert.deepEqual([added[2].source, added[3].control, added[3].controls], [{ kind: 'master' }, undefined, undefined]);

  // The envelope's inspector has a control for each stage, and a parameter dropped on a quarter
  // of it goes to that quarter's stage.
  await editor.getByTestId('screen-widget-4').click();
  await editor.getByTestId('screen-widget-stage-release').selectOption('encoder/7');
  await page.waitForFunction(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    const c = state.rack.pages[0]?.screenLayout?.widgets?.[4]?.controls?.[3];
    return c?.kind === 'encoder' && c.index === 7;
  });
  const env = (await widgets())[4];
  const stageBox = await stage.boundingBox();
  await page.getByTestId('surface-param').filter({ hasText: 'Wave' }).dragTo(stage, {
    targetPosition: { x: ((env.x + env.w * 0.375) * stageBox.width) / 480, y: ((env.y + env.h / 2) * stageBox.height) / 272 } });
  await page.waitForFunction(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    return state.rack.pages[0].slots.some((s) => s.kind === 'fader' && s.index === 1 && s.assigned);
  });
  assert.equal((await widgets()).length, 8, 'dropped on the envelope, a parameter makes no new dial');

  // A meter reads the master or a part of the rack, and the keyboard's page draws all four.
  await editor.getByTestId('screen-widget-6').click();
  assert.ok((await editor.getByTestId('screen-widget-source').locator('option').allInnerTexts()).includes('Master'));
  const meter = (await widgets())[6];
  await page.waitForFunction(([x, y, w, h]) => {
    const c = document.querySelector('[data-testid=screen-layout-canvas]');
    const { data } = c.getContext('2d').getImageData(x, y, w, h);
    let lit = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i] + data[i + 1] + data[i + 2] > 200) lit += 1;
    return lit > 40;
  }, [meter.x, meter.y, meter.w, meter.h]);
  assert.equal(await editor.getByTestId('screen-layout-failure').count(), 0);
  await shot('5-step-three');
  for (let i = 0; i < 4; i++) {
    await editor.getByTestId('screen-widget-4').click();
    await page.keyboard.press('Delete');
  }
  await count('4 of 24');

  // A player shows a page's screen and does not lay it out.
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.setTryAsPlayer(true);
  });
  await page.getByTestId('surface-region-screen').waitFor({ state: 'detached' });
  assert.equal(await editor.count(), 0);
  assert.equal((await widgets()).length, 4, 'the layout is still the page\'s');

  assert.deepEqual(errors, [], 'no page errors');
} finally {
  await browser.close();
  await server.close();
}
console.log('screenLayoutEditor: a page\'s screen is laid out by hand in the Controller');
