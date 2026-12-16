// The switches above the pads as page shortcuts, in a real browser: a switch selected in the
// Controller's drawing is given a page to go to, the Screen tab's page strip names it and lights
// the page that is showing, "copy to all pages" puts it on every page, and Manage pages' page map
// draws it as an arrow, makes one by a drag from page to page, and clears one from its label.
// PAGE_SWITCH_SHOTS=dir/ keeps a picture of each stage.
import { createServer } from 'vite';
import { chromium } from 'playwright-core';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { chromiumLaunchOptions, DEV_SERVER_FIRST_LOAD_MS } from './chromiumLaunch.mjs';

const SHOTS = process.env.PAGE_SWITCH_SHOTS ?? '';
const server = await createServer({
  configFile: fileURLToPath(new URL('../vite.config.js', import.meta.url)),
  root: fileURLToPath(new URL('..', import.meta.url)),
  cacheDir: fileURLToPath(new URL('../node_modules/.vite-page-switch-check', import.meta.url)),
  optimizeDeps: { entries: ['host.html'] },
  server: { host: '127.0.0.1', port: 18794, strictPort: true },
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
  const shot = async (name, target = page.getByTestId('host-surface-panel')) => { if (SHOTS) await target.screenshot({ path: `${SHOTS}/${name}.png` }); };

  // Three named pages.
  const pages = await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    for (let i = 0; i < 3; i += 1) store.addControlPage();
    let state; store.hostState.subscribe((value) => { state = value; })();
    const made = state.rack.pages.slice(-3);
    ['Osc', 'Filter', 'Amp env'].forEach((name, i) => store.renameControlPage(made[i].pageId, name));
    store.showControlPage?.(made[1].pageId);
    return made.map((p) => p.pageId);
  });
  const [osc, filter, amp] = pages;
  const switchesOf = (pageId) => page.evaluate(async (pageId) => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    const found = state.rack.pages.find((p) => p.pageId === pageId);
    return Object.fromEntries((found?.slots ?? []).filter((s) => s.kind === 'switch' && s.commandSteps?.length)
      .map((s) => [s.index, s.commandSteps[0].target]));
  }, pageId);

  // Choose the Filter page in the drawing's page menu, then select switch S3 and send it to Amp env.
  const menu = page.getByTestId('host-surface-panel').locator('select').filter({ has: page.locator(`option[value="${filter}"]`) }).first();
  await menu.selectOption(filter);
  await page.getByTestId('surface-button-division-3').click();
  const editor = page.getByTestId('surface-switch-editor');
  await editor.waitFor();
  await editor.getByTestId('surface-switch-page').selectOption(amp);
  await page.waitForFunction(() => /S3/.test(document.querySelector('[data-testid=surface-switch-summary]')?.innerText ?? ''));
  assert.deepEqual(await switchesOf(filter), { 3: amp }, 'S3 on Filter goes to Amp env');
  await page.getByTestId('surface-button-division-1').click();
  await editor.getByTestId('surface-switch-page').selectOption(osc);
  assert.match(await page.getByTestId('surface-button-division-3').innerText(), /Amp env/, 'the drawing names where a switch goes');
  await shot('1-switch');

  // The Screen tab: a page strip names the switches and lights the page that is showing.
  await page.getByTestId('surface-region-screen').click();
  await page.getByTestId('screen-layout-editor').waitFor();
  await page.getByTestId('screen-add-strip').click();
  const faces = page.getByTestId('screen-strip-faces');
  await faces.waitFor();
  const text = await faces.innerText();
  assert.ok(/Osc/.test(text) && /Amp env/.test(text), `the strip's tiles name the pages (${text})`);
  await shot('2-strip');

  // A parameter dropped on a tile goes to that tile's switch, and on an envelope's quarter to
  // that stage; not to the first switch or the first stage, which the widget's own box names.
  await page.getByTestId('screen-add-envelope').click();
  const placed = await page.evaluate(async (pageId) => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    const { stripTiles } = await import('/src/CE_Application/screen/screenLayout.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    const widgets = state.rack.pages.find((p) => p.pageId === pageId).screenLayout.widgets;
    const strip = widgets.find((w) => w.kind === 'strip'), envelope = widgets.find((w) => w.kind === 'envelope');
    return { tile: stripTiles(strip)[4], envelope };
  }, filter);
  const stageBox = await page.locator('[data-screen-stage]').boundingBox();
  const onStage = (x, y) => [stageBox.x + (x * stageBox.width) / 480, stageBox.y + (y * stageBox.height) / 272];
  const dropParam = async (name, [x, y]) => {
    const chip = await page.getByTestId('surface-param').filter({ hasText: name }).first().boundingBox();
    await page.mouse.move(chip.x + chip.width / 2, chip.y + chip.height / 2);
    await page.mouse.down();
    await page.mouse.move(chip.x + chip.width / 2 + 30, chip.y + chip.height / 2 + 30, { steps: 4 });
    await page.mouse.move(x, y, { steps: 8 });
    await page.mouse.up();
  };
  const slotOn = (kind, index) => page.evaluate(async ([pageId, kind, index]) => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    const slot = state.rack.pages.find((p) => p.pageId === pageId)?.slots?.find((s) => s.kind === kind && s.index === index);
    return slot?.assigned ? slot.parameterId : '';
  }, [filter, kind, index]);
  await dropParam('Cutoff', onStage(placed.tile.x + placed.tile.w / 2, placed.tile.y + placed.tile.h / 2));
  await page.waitForTimeout(300);
  assert.deepEqual([await slotOn('switch', 5), await slotOn('switch', 1)], ['cutoff', ''],
    'dropped on S5\'s tile, the parameter is S5\'s, not S1\'s');
  const env = placed.envelope;
  await dropParam('Wave', onStage(env.x + env.w * 0.875, env.y + env.h / 2));
  await page.waitForTimeout(300);
  const release = env.controls[3], attack = env.controls[0];
  assert.deepEqual([await slotOn(release.kind, release.index), await slotOn(attack.kind, attack.index)], ['wave', ''],
    'dropped on the envelope\'s last quarter, the parameter is the release stage\'s, not the attack\'s');

  // Copy Filter's switches to every page.
  await page.getByTestId('surface-region-pads').click().catch(() => {});
  await page.getByTestId('surface-button-division-3').click();
  await page.getByTestId('surface-switch-copy').click();
  await page.waitForFunction(async ([osc, amp]) => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    return state.rack.pages.find((p) => p.pageId === osc)?.slots?.some((s) => s.kind === 'switch' && s.index === 3 && s.commandSteps?.[0]?.target === amp);
  }, [osc, amp]);
  assert.deepEqual(await switchesOf(osc), { 1: osc, 3: amp }, 'Osc has Filter\'s switches');

  // The page map: arrows for what is there, a drag makes one, a label clears one.
  await page.getByRole('button', { name: 'Manage pages' }).click();
  const manager = page.getByRole('region', { name: 'Manage pages' });
  await manager.getByTestId('page-map-toggle').click();
  const map = manager.getByTestId('page-map');
  await map.waitFor();
  // S3 to Amp env is on all three pages now: one badge on Amp env, not three arrows.
  await map.getByTestId(`page-map-shared-${amp}-3`).waitFor();
  assert.equal(await map.getByTestId(`page-map-edge-${filter}-3`).count(), 0, 'a shared switch is not drawn as arrows');
  await manager.getByTestId('page-map-every-arrow').check();
  await map.getByTestId(`page-map-edge-${filter}-3`).waitFor();
  await map.getByTestId(`page-map-edge-${osc}-3`).waitFor();
  const from = await map.getByTestId(`page-map-${amp}`).boundingBox();
  const to = await map.getByTestId(`page-map-${filter}`).boundingBox();
  await page.mouse.move(from.x + from.width / 2, from.y + from.height / 2);
  await page.mouse.down();
  await page.mouse.move((from.x + to.x) / 2 + 40, (from.y + to.y) / 2 + 20, { steps: 6 });
  await page.mouse.move(to.x + to.width / 2, to.y + to.height / 2, { steps: 6 });
  await page.mouse.up();
  await page.waitForFunction(async ([amp, filter]) => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    return state.rack.pages.find((p) => p.pageId === amp)?.slots?.some((s) => s.kind === 'switch' && s.commandSteps?.[0]?.target === filter);
  }, [amp, filter]);
  const ampSwitches = await switchesOf(amp);
  assert.ok(Object.values(ampSwitches).includes(filter), `a drag from Amp env to Filter gives Amp env a switch to Filter (${JSON.stringify(ampSwitches)})`);
  await shot('3-map', map);
  await map.getByTestId(`page-map-edge-${osc}-3`).click();
  await map.getByTestId(`page-map-edge-${osc}-3`).waitFor({ state: 'detached' });
  assert.deepEqual(await switchesOf(osc), { 1: osc }, 'clicking an arrow\'s label clears that switch');

  assert.deepEqual(errors, []);
  console.log('Page switches: a switch given a page, named on the strip, copied, and drawn, made and cleared on the map.');
} finally { await browser.close(); await server.close(); }
