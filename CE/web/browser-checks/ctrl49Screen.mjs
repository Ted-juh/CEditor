// The HoSTage CTRL49 screen preview, in a real browser: the embedded display page
// (tools/ctrl49/Hostage_MultiKnob.lua) runs under wasmoon for every scene, draws something, and
// reports a Lua failure where you can read it instead of leaving a black screen.
//
// Served by the app's own Vite config, because the preview reads the page from tools/ctrl49 and
// that permission lives there. CTRL49_SCREENSHOT=dir/ saves one PNG per scene.
import { createServer } from 'vite';
import { chromium } from 'playwright-core';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { chromiumLaunchOptions, DEV_SERVER_FIRST_LOAD_MS } from './chromiumLaunch.mjs';

const root = fileURLToPath(new URL('..', import.meta.url));
const server = await createServer({
  configFile: fileURLToPath(new URL('../vite.config.js', import.meta.url)),
  root,
  cacheDir: fileURLToPath(new URL('../node_modules/.vite-ctrl49-screen-check', import.meta.url)),
  optimizeDeps: { entries: ['ctrl49.html'] },
  server: { host: '127.0.0.1', port: 18771, strictPort: true },
  logLevel: 'error',
});
await server.listen();
const browser = await chromium.launch(chromiumLaunchOptions({ channel: 'msedge' }));

try {
  const page = await browser.newPage({ viewport: { width: 1600, height: 1100 } });
  page.setDefaultTimeout(20000);
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await page.goto(`http://127.0.0.1:${server.httpServer.address().port}/ctrl49.html`, { timeout: DEV_SERVER_FIRST_LOAD_MS });

  // The canvas, as numbers: how many pixels are lit at all, and how many are the page's orange.
  const measure = () => page.evaluate(() => {
    const c = document.querySelector('[data-testid=ctrl49-canvas]');
    const { data } = c.getContext('2d').getImageData(0, 0, c.width, c.height);
    let lit = 0, orange = 0;
    for (let i = 0; i < data.length; i += 4) {
      const [r, g, b] = [data[i], data[i + 1], data[i + 2]];
      if (r + g + b > 120) lit++;
      if (r > 200 && g > 100 && g < 190 && b < 60) orange++;
    }
    return { lit, orange };
  });
  const sentCalls = () => page.getByTestId('ctrl49-sent').locator('.call b').allInnerTexts();

  // The first draw lands once wasmoon has loaded; wait for it rather than for a timer.
  await page.waitForFunction(() => document.querySelectorAll('[data-testid=ctrl49-sent] .call').length > 2);

  const scenes = {
    splash: ['init', 'set_mode', 'set_intro', 'draw'],
    control: ['init', 'set_mode', 'set_labels', 'set_values', 'draw'],
    performance: ['init', 'set_mode', 'set_labels', 'set_values', 'draw'],
    browse: ['init', 'set_mode', 'set_labels', 'set_values', 'draw'],
    layers: ['init', 'set_mode', 'set_layers', 'draw'],
    soundcheck: ['init', 'set_mode', 'set_check', 'draw'],
    discover: ['init', 'set_mode', 'set_discover', 'draw'],
    cue: ['init', 'set_mode', 'set_cue', 'draw'],
    changes: ['init', 'set_mode', 'set_changes', 'draw'],
    meters: ['init', 'set_mode', 'set_meters', 'draw'],
    live: ['init', 'set_mode', 'set_live', 'draw'],
    effect: ['init', 'set_mode', 'set_effect', 'draw'],
    custom: ['init', 'set_mode', 'set_labels', 'set_values', 'draw'],
  };
  const drawn = {};
  for (const [scene, calls] of Object.entries(scenes)) {
    await page.locator(`[data-scene=${scene}]`).click();
    await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => r())));
    // Wait for this scene's calls, not just as many calls: two scenes can send the same number.
    await page.waitForFunction((want) => [...document.querySelectorAll('[data-testid=ctrl49-sent] .call b')]
      .map((b) => b.innerText).join() === want, calls.join()).catch(() => {});
    assert.deepEqual(await sentCalls(), calls, `${scene}: the calls the host makes, in its order`);
    assert.equal(await page.getByTestId('ctrl49-error').count(), 0, `${scene}: the page ran without a Lua error`);
    drawn[scene] = await measure();
    assert.ok(drawn[scene].lit > 2000, `${scene}: the page drew something (${drawn[scene].lit} lit pixels)`);
    assert.ok(drawn[scene].orange > 300, `${scene}: in the page's own colours (${drawn[scene].orange} orange)`);
    if (process.env.CTRL49_SCREENSHOT)
      await page.getByTestId('ctrl49-canvas').screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-${scene}.png` });
  }
  assert.ok(drawn.splash.orange > drawn.control.orange, 'the splash is the logo, not the knob page');

  // A value change redraws: the knob under slot 1 fills as its value rises.
  await page.locator('[data-scene=control]').click();
  const slotValue = page.getByLabel('Slot 1 value');
  await slotValue.fill('0');
  const empty = await measure();
  await slotValue.fill('127');
  const full = await measure();
  assert.ok(full.orange > empty.orange + 100, `turning slot 1 up fills its knob (${empty.orange} -> ${full.orange})`);

  // The splash plays in: frame 0 is the background, the last frame the whole logo, and Play
  // walks from one to the other at the session's rate.
  await page.locator('[data-scene=splash]').click();
  const introFrame = page.getByLabel('Intro frame');
  const last = Number(await introFrame.getAttribute('max'));
  await introFrame.fill('0');
  const dark = await measure();
  await introFrame.fill(String(last));
  const whole = await measure();
  assert.ok(dark.orange < 2000 && whole.orange > dark.orange + 2000,
    `the intro starts dark and ends on the logo (${dark.orange} -> ${whole.orange} orange)`);
  await page.getByTestId('ctrl49-play-intro').click();
  await page.waitForFunction((end) => document.querySelector('[data-testid=ctrl49-intro-frame]')?.value === String(end), last,
    { timeout: last * 50 + 5000 });
  assert.equal((await measure()).orange, whole.orange, 'played through, it lands on the same picture');

  // A call the page does not define is named, where it can be read.
  await page.locator('[data-scene=custom]').click();
  await page.getByTestId('ctrl49-calls').fill('set_labels s"X"\nset_vu 1 2 3');
  await page.getByTestId('ctrl49-error').waitFor();
  assert.match(await page.getByTestId('ctrl49-error').innerText(), /no function 'set_vu'/);

  // The same page, inside HoSTage: the Controller workspace's screen card draws with no keyboard
  // (the browser has no broker, so the store's stand-in feeds it), and its Page buttons page.
  const host = await browser.newPage({ viewport: { width: 1500, height: 1300 } });
  host.setDefaultTimeout(20000);
  host.on('pageerror', (e) => errors.push(e.message));
  // host.html is a second entry this dev server compiles from cold, as ctrl49.html was: it gets the same
  // time. On the default 20 s it timed out on a slow CI runner (2026-12-10).
  await host.goto(`http://127.0.0.1:${server.httpServer.address().port}/host.html`, { timeout: DEV_SERVER_FIRST_LOAD_MS });
  await host.getByRole('button', { name: 'Controller', exact: true }).click();
  const card = host.getByTestId('ctrl49-screen-card');
  await card.scrollIntoViewIfNeeded();
  await host.waitForFunction(() => {
    const c = document.querySelector('[data-testid=ctrl49-screen-canvas]');
    if (!c) return false;
    const { data } = c.getContext('2d').getImageData(0, 0, c.width, c.height);
    let orange = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i] > 200 && data[i + 1] > 100 && data[i + 1] < 190 && data[i + 2] < 60) orange++;
    return orange > 300;
  });
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'the card ran the display page');
  assert.match(await host.getByTestId('ctrl49-screen-status').innerText(), /No CTRL49 connected — shown here only/);
  assert.match(await host.getByTestId('ctrl49-page').innerText(), /^Clips & Scenes$/,
    'a rack with no control pages shows the performance page, as the keyboard would');
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-card.png` });

  // The two stage pages are not there until asked for, and then follow the performance page.
  const canvasLit = () => host.evaluate(() => {
    const c = document.querySelector('[data-testid=ctrl49-screen-canvas]');
    const { data } = c.getContext('2d').getImageData(0, 0, c.width, c.height);
    let lit = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i] + data[i + 1] + data[i + 2] > 120) lit++;
    return lit;
  });
  const pageLabel = () => host.getByTestId('ctrl49-page').innerText();
  const openPage = name => card.getByRole('button',{name,exact:true}).click();
  const performanceLit = await canvasLit();
  await openPage('Layers');
  const soundcheckToggle = card.getByRole('button',{name:'Soundcheck',exact:true});
  assert.equal(await soundcheckToggle.isDisabled(),true);
  await host.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.hostState.update((s) => ({ ...s, licence: { ...s.licence,
      features: s.licence.features.map((f) => ({ ...f, allowed: true })) } }));
  });
  await openPage('Soundcheck');
  await host.waitForFunction(() => /^Soundcheck$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));
  assert.equal(await card.locator('.encoder').nth(7).locator('.label').innerText(), 'Check again');
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'the page draws set_check');
  assert.ok(await canvasLit() > 2000, 'and draws something');
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-soundcheck.png` });

  await openPage('Layers');
  await host.waitForFunction(() => /Layers/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));
  assert.match(await pageLabel(), /^Layers$/, 'the Layers shortcut opens Layers');
  assert.match(await host.getByTestId('ctrl49-hint').innerText(), /Encoder 1 picks the part/);
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'the page draws set_layers');
  await host.waitForFunction((before) => {
    const c = document.querySelector('[data-testid=ctrl49-screen-canvas]');
    const { data } = c.getContext('2d').getImageData(0, 0, c.width, c.height);
    let lit = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i] + data[i + 1] + data[i + 2] > 120) lit++;
    return lit > 2000 && lit !== before;
  }, performanceLit);
  const encoderOne = card.locator('.encoder').first();
  assert.equal(await encoderOne.locator('.label').innerText(), 'Part', 'encoder 1 is named for what it does here');
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-layers.png` });

  await openPage('Soundcheck');
  await host.waitForFunction(() => /Soundcheck/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));
  assert.match(await pageLabel(), /^Soundcheck$/, 'the Soundcheck shortcut reopens Soundcheck');

  await openPage('Clips & Scenes');
  await host.waitForFunction(() => /^Clips & Scenes$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));

  // DISCOVER: the demo library has a taste in it, so the page lists what it would suggest, and
  // its pads are live (each auditions its row) where the other two pages' are not.
  await openPage('Discover');
  await host.waitForFunction(() => /^Discover$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'the page draws set_discover');
  assert.equal(await encoderOne.locator('.label').innerText(), 'Pick');
  assert.match(await encoderOne.locator('.value').innerText(), /^1 \/ \d+$/, 'and says where in the list it is');
  const firstPad = card.locator('.pad').first();
  assert.equal(await firstPad.isDisabled(), false, 'on DISCOVER the pads play');
  assert.equal(await firstPad.getAttribute('title'), 'Audition row 1');
  // The demo library has one sound never opened, a pad: E3 keeps the list to its kind.
  const kindValue = card.locator('.encoder').nth(2).locator('.value');
  assert.equal(await kindValue.innerText(), 'Every kind');
  await card.locator('.encoder').nth(2).getByRole('button', { name: 'Encoder 3 up' }).click();
  await host.waitForFunction(() => document.querySelectorAll('[data-testid=ctrl49-screen-card] .encoder .value')[2].innerText === 'Pad');
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-discover.png` });
  await openPage('Clips & Scenes');
  await host.waitForFunction(() => /^Clips & Scenes$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));

  // CUE: the setlist read mid-show (the licence above allows setlists). Encoder 1 is the pick.
  await openPage('Cue');
  await host.waitForFunction(() => /^Cue$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'the page draws set_cue');
  assert.equal(await encoderOne.locator('.label').innerText(), 'Pick a song');
  assert.ok(await canvasLit() > 2000, 'and draws something');
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-cue.png` });
  await openPage('Clips & Scenes');
  await host.waitForFunction(() => /^Clips & Scenes$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));

  // CHANGES: the preview has no plug-in to read changes through, and the page says so.
  await openPage('Changes');
  await host.waitForFunction(() => /^Changes$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'the page draws set_changes');
  assert.ok(await canvasLit() > 1000, 'and draws why there is nothing to compare');
  await openPage('Clips & Scenes');
  await host.waitForFunction(() => /^Clips & Scenes$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));

  // LIVE: the mock rack's focused part, its lane plain until drawn; encoder 2 draws one.
  await openPage('Live / Arp');
  await host.waitForFunction(() => /^Live$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'the page draws set_live');
  assert.ok(await canvasLit() > 1000, 'and draws the lane and the keys');
  // Shift + pad ends the lane at that step (here a Shift-click on the card's pad); the cursor
  // still walks all sixteen places, and past the end there is no step for encoders 2-5 to turn.
  const liveValue = (n) => host.getByTestId(`ctrl49-encoder-${n}-value`);
  assert.equal(await liveValue(1).innerText(), '1 / 16', 'sixteen plain steps to begin with');
  for (let i = 0; i < 3; i++) await host.getByTestId('ctrl49-encoder-3-up').click();
  assert.equal(await liveValue(3).innerText(), '0', 'three detents stay within the octave gap');
  await host.getByTestId('ctrl49-encoder-3-up').click();
  await host.waitForFunction(() => document.querySelector('[data-testid=ctrl49-encoder-3-value]').innerText === '+1');

  const stepFlags = () => host.locator('.ctrl49-screen .pads .pad').evaluateAll(buttons =>
    buttons.map(b => b.getAttribute('aria-pressed')));
  const beforePick = await stepFlags();
  const gridPoint = await card.locator('canvas').evaluate(c => {
    const box = c.getBoundingClientRect();
    return { x: box.left + c.clientLeft + 250 * c.clientWidth / 480,
             y: box.top + c.clientTop + 60 * c.clientHeight / 272 };
  });
  await host.mouse.click(gridPoint.x, gridPoint.y);
  await host.waitForFunction(() => document.querySelector('[data-testid=ctrl49-encoder-1-value]').innerText === '9 / 16');
  assert.deepEqual(await stepFlags(), beforePick);
  for (let i = 0; i < 8; i++) await card.getByRole('button', { name: 'Encoder 1 down', exact: true }).click();
  await host.locator('.ctrl49-screen .pads .pad').nth(3).click({ modifiers: ['Shift'] });
  await host.waitForFunction(() => document.querySelector('[data-testid=ctrl49-encoder-1-value]').innerText === '1 / 4');
  for (let i = 0; i < 5; i++) await host.getByTestId('ctrl49-encoder-1-up').click();
  await host.waitForFunction(() => document.querySelector('[data-testid=ctrl49-encoder-1-value]').innerText === '6 / 4');
  assert.equal(await liveValue(2).innerText(), '–', 'past the end of the lane there is no velocity to turn');
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'and the page still draws');
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-live.png` });
  await host.locator('.ctrl49-screen .pads .pad').nth(7).click({ modifiers: ['Shift'] });
  await host.waitForFunction(() => document.querySelector('[data-testid=ctrl49-encoder-1-value]').innerText === '6 / 8');
  assert.equal(await liveValue(2).innerText(), '100', 'made longer again, the step under the cursor is one of the lane\'s');
  await openPage('Clips & Scenes');
  await host.waitForFunction(() => /^Clips & Scenes$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));

  // METERS: the demo plays no audio, so the strips are silent; encoder 1 moves the first fader.
  await openPage('Mixer');
  await host.waitForFunction(() => /^Mixer$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));
  assert.equal(await host.getByTestId('ctrl49-screen-failure').count(), 0, 'the page draws set_meters');
  assert.ok(await canvasLit() > 1000, 'and draws the strips');
  const metersCanvas = card.locator('canvas');
  await metersCanvas.scrollIntoViewIfNeeded();
  // x=322 is inside the master strip for both the classic and Neon Glass layouts.
  const masterPoint = await metersCanvas.evaluate(c => {
    const box = c.getBoundingClientRect();
    return { x: box.left + c.clientLeft + 444 * c.clientWidth / 480,
             y: box.top + c.clientTop + 100 * c.clientHeight / 272 };
  });
  const mainLevel = () => host.evaluate(async () => {
    const {hostState} = await import('/src/CE_Application/stores/instrumentHost.js');
    let value; hostState.subscribe(s => value = s.product.daw.masterLevel)();
    return value;
  });
  const beforeDrag = await mainLevel();
  await host.mouse.move(masterPoint.x, masterPoint.y);
  await host.mouse.down();
  await host.mouse.move(masterPoint.x, masterPoint.y + 24, { steps: 6 });
  await host.mouse.up();
  assert.ok(await mainLevel() < beforeDrag, 'dragging Main with the mouse lowers the master level');
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-meters.png` });
  await host.evaluate(async () => (await import('/src/CE_Application/stores/instrumentHost.js')).addLiveInput());
  assert.equal(await card.getByRole('group',{name:'Desk pads'}).count(),0);
  await card.getByRole('button',{name:'Open strip'}).click();
  const processing = card.getByRole('group',{name:'Channel controls'});
  await processing.getByRole('button',{name:'EQ',exact:true}).click();
  assert.equal(await processing.getByRole('button',{name:'EQ',exact:true}).getAttribute('aria-pressed'),'true');
  const band = liveValue(3);
  await card.getByTestId('ctrl49-encoder-3-up').click();
  assert.match(await band.innerText(),/0.5 dB/);
  await card.getByTestId('ctrl49-encoder-3-up').click({modifiers:['Shift']});
  assert.match(await band.innerText(),/0.5 dB.*103 Hz/);
  assert.ok(await canvasLit()>1000 && await card.getByTestId('ctrl49-screen-failure').count()===0);
  await processing.getByRole('button',{name:'Back to desk'}).click();
  await card.getByRole('button',{name:'Open strip'}).waitFor();
  const monitor = await host.evaluate(async () => {
    const s=await import('/src/CE_Application/stores/instrumentHost.js');
    s.addReturn('Stage left');
    let id; s.hostState.subscribe(state=>id=state.rack.returns.at(-1).returnId)();
    s.setReturnOutput(id,1);
    return id;
  });
  for(let i=0;i<6;i++) await card.getByRole('button',{name:'Next desk bank'}).click();
  await card.getByRole('button',{name:'Open strip'}).click();
  const mixPads=card.getByRole('group',{name:'Monitor mix controls'});
  await mixPads.waitFor();
  await card.getByTestId('ctrl49-encoder-1-up').click();
  await host.evaluate(async()=> (await import('/src/CE_Application/stores/instrumentHost.js')).setTalkbackInput(0));
  const talk=mixPads.getByRole('button',{name:'Hold to talk'});
  await talk.focus();
  await host.keyboard.down('Space');
  assert.equal(await talk.getAttribute('aria-pressed'),'true');
  await host.keyboard.up('Space');
  assert.equal(await talk.getAttribute('aria-pressed'),'false');
  await talk.dispatchEvent('keydown',{key:'Enter'});
  assert.equal(await talk.getAttribute('aria-pressed'),'true');
  await host.evaluate(()=>window.dispatchEvent(new Event('blur')));
  assert.equal(await talk.getAttribute('aria-pressed'),'false','a lost window releases talkback');
  const monitorPan = await host.evaluate(async id=>{
    const s=await import('/src/CE_Application/stores/instrumentHost.js');
    let input; s.hostState.subscribe(state=>input=state.rack.parts.find(p=>p.liveInput))();
    return [input.pan,input.sends.find(send=>send.returnId===id)?.pan];
  },monitor);
  assert.deepEqual(monitorPan,[0,.02]);
  await mixPads.getByRole('button',{name:'Back to desk'}).click();
  await openPage('Clips & Scenes');
  await host.waitForFunction(() => /^Clips & Scenes$/.test(document.querySelector('[data-testid=ctrl49-page]').innerText));

  await host.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.addControlPage();
    store.addControlPage();
  });
  const tabs = card.getByRole('group', { name: 'Control pages', exact: true });
  await tabs.getByRole('button', { name: 'Surface - 2' }).click();
  await card.getByRole('button', { name: 'Rename selected control page' }).click();
  const nameInput = card.getByRole('textbox', { name: 'Control page name' });
  await nameInput.fill('Tyrell Filters');
  await nameInput.press('Enter');
  assert.equal(await tabs.getByRole('button', { name: 'Tyrell Filters' }).getAttribute('aria-pressed'), 'true');
  assert.match(await pageLabel(), /2\s*\/\s*2\s*Tyrell Filters/);
  // A page's own layout: its widgets where they were put, in place of the eight knobs. With
  // nothing assigned there is nothing to lay out; a layout given to the page is drawn, and
  // "Standard screen" takes it away again.
  const layoutTools = card.getByRole('group', { name: 'Screen layout', exact: true });
  const layOut = layoutTools.getByRole('button', { name: 'Lay out screen', exact: true });
  assert.equal(await layOut.isDisabled(), true, 'a page with nothing assigned has nothing to lay out');
  // With nothing assigned a widget is drawn unlit, as an empty knob is: a bar is its track, a
  // shade above the background. Count what is brighter than the background where the bar goes.
  const count = (c) => {
    const { data } = c.getContext('2d').getImageData(8, 40, 40, 220);
    let drawn = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i] + data[i + 1] + data[i + 2] > 60) drawn += 1;
    return drawn;
  };
  const drawnAtLeft = () => host.evaluate(`(${count})(document.querySelector('[data-testid=ctrl49-screen-canvas]'))`);
  const before = await drawnAtLeft();
  await host.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state; store.hostState.subscribe((value) => { state = value; })();
    const page = state.rack.pages.find((p) => p.name === 'Tyrell Filters');
    store.setScreenLayout(page.pageId, { version: 1, widgets: [
      { kind: 'label', x: 8, y: 4, w: 464, h: 20 },
      { kind: 'bar', x: 8, y: 40, w: 40, h: 220, control: { kind: 'fader', index: 0 } },
      { kind: 'dial', x: 360, y: 60, w: 80, h: 80, control: { kind: 'encoder', index: 0 } },
    ] });
  });
  const standard = layoutTools.getByRole('button', { name: 'Standard screen', exact: true });
  await standard.waitFor();
  await host.waitForFunction(`(${count})(document.querySelector('[data-testid=ctrl49-screen-canvas]')) >= ${before + 1500}`);
  assert.equal(await card.getByTestId('ctrl49-screen-failure').count(), 0);
  await standard.click();
  await standard.waitFor({ state: 'detached' });
  await host.waitForFunction(`(${count})(document.querySelector('[data-testid=ctrl49-screen-canvas]')) <= ${before + 100}`);

  await card.getByRole('button', { name: 'Clips & Scenes', exact: true }).click();
  await host.waitForFunction(() => document.querySelector('[data-testid=ctrl49-page]').innerText === 'Clips & Scenes');

  const minus = card.getByRole('button', { name: 'Remove selected ADSR page' });
  assert.equal(await minus.isDisabled(), true);
  await card.getByRole('button', { name: 'Add ADSR page', exact: true }).click();
  await tabs.getByRole('button', { name: 'ADSR', exact: true }).click();
  assert.match(await card.getByTestId('ctrl49-hint').innerText(), /assign Attack to E1/i);
  assert.equal(await card.getByTestId('ctrl49-screen-failure').count(), 0);

  const groupMarker=card.locator('.nav-label[aria-current="true"]');
  assert.equal(await groupMarker.innerText(),'A · Controls');
  assert.equal(await groupMarker.evaluate(el=>getComputedStyle(el).borderInlineStartWidth),'4px');
  await minus.click();
  const confirmation = card.getByRole('group',{name:'Confirm ADSR removal'});
  await confirmation.getByRole('button',{name:'Cancel'}).click();
  await minus.click();
  await confirmation.getByRole('button',{name:'Remove ADSR?'}).click();
  await tabs.getByRole('button',{name:'ADSR',exact:true}).waitFor({state:'detached'});

  await card.getByRole('button', { name: 'Master EQ', exact: true }).click();
  await host.waitForFunction(() => document.querySelector('[data-testid=ctrl49-page]').innerText === 'Master EQ');
  assert.equal(await groupMarker.innerText(),'B · Rack');
  assert.equal(await encoderOne.locator('.label').innerText(), 'Band');
  assert.match(await host.getByTestId('surface-encoder-1').getAttribute('title'), /Band/);
  assert.equal(await card.getByTestId('ctrl49-screen-failure').count(), 0);
  await card.getByRole('button', { name: 'Encoder 3 up', exact: true }).click();
  assert.equal(await host.evaluate(async () => {
    const {get} = await import('/node_modules/svelte/src/store/index-client.js');
    const {hostState} = await import('/src/CE_Application/stores/instrumentHost.js');
    return get(hostState).rack.masterEq.bands[0].gain;
  }), 0.5, 'EQ preview turns the selected band gain');
  await card.getByRole('button', { name: 'Encoder 6 up', exact: true }).click();
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-eq.png` });
  assert.equal(await card.getByRole('button',{name:'Help',exact:true}).count(),0);
  await host.evaluate(async()=>{
    const {surfaceInput}=await import('/src/CE_Application/stores/instrumentHost.js');
    for(const [cc,v] of [[58,127],[65,127],[58,0]]) surfaceInput(cc,v);
  });
  await host.waitForFunction(() => document.querySelector('[data-testid=ctrl49-page]').innerText === 'Help');
  assert.equal(await card.getByTestId('ctrl49-screen-failure').count(), 0);
  if (process.env.CTRL49_SCREENSHOT) await card.screenshot({ path: `${process.env.CTRL49_SCREENSHOT}ctrl49-host-help.png` });

  await host.getByTestId('host-workspace-rack').click();
  await host.getByTestId('dock-tab-chain').click();
  await host.getByLabel('Showing the chain of').selectOption('master');
  const eqDock = host.getByRole('region', {name:'Master EQ',exact:true});
  const eqBands = () => host.evaluate(async()=>{const s=await import('/src/CE_Application/stores/instrumentHost.js');let v;s.hostState.subscribe(x=>{v=x;})();return v.rack.masterEq.bands;});
  // A point goes where it is dragged: sideways the tone, up the gain.
  const [pointBefore,dot] = [(await eqBands())[1], await eqDock.getByRole('slider',{name:'Mid 1 point',exact:true}).locator('.dot').boundingBox()];
  await host.mouse.move(dot.x+dot.width/2,dot.y+dot.height/2);
  await host.mouse.down();
  await host.mouse.move(dot.x+dot.width/2+40,dot.y+dot.height/2-20,{steps:6});
  await host.mouse.up();
  const pointAfter = (await eqBands())[1];
  assert.ok(pointAfter.frequency > pointBefore.frequency && pointAfter.gain > pointBefore.gain, `the EQ point follows the hand (${JSON.stringify(pointAfter)})`);
  if (process.env.CTRL49_SCREENSHOT) await eqDock.screenshot({path:`${process.env.CTRL49_SCREENSHOT}eq-dock.png`});

  const press = (group,name) => eqDock.getByRole('group',{name:group,exact:true}).getByRole('button',{name,exact:true}).click();
  await press('Kind of EQ','Graphic');
  await press('Graphic EQ preset','Warm');
  await eqDock.getByRole('slider',{name:'250 Hz gain',exact:true}).focus();
  await host.keyboard.press('ArrowUp');
  await eqDock.getByRole('button',{name:'Save as User 1'}).click();
  await press('Graphic EQ preset','Flat');
  await press('Graphic EQ preset','User 1');
  const saved = await eqDock.getByRole('slider',{name:'250 Hz gain',exact:true}).inputValue();
  assert.equal(saved,'1.5','user preset restores edited Warm curve');
  await press('Bands','32');
  assert.equal(await eqDock.getByRole('slider',{name:'160 Hz gain',exact:true}).count(),1);
  await press('Bands','4');
  assert.equal(await eqDock.locator('.strip input').count(),4);
  await press('Bands','8');
  assert.equal(await eqDock.getByRole('slider',{name:'250 Hz gain',exact:true}).inputValue(),saved);
  await eqDock.getByRole('button',{name:'Show on CTRL49'}).click();
  await host.getByRole('button',{name:'Controller',exact:true}).click();
  await host.evaluate(async()=>{const s=await import('/src/CE_Application/stores/instrumentHost.js');s.setControlScreenSkin(4);});
  await card.getByRole('button',{name:'Encoder 3 up',exact:true}).click();
  assert.equal(await host.getByTestId('ctrl49-encoder-3-value').innerText(),'2.0 dB');
  assert.equal(await card.getByTestId('ctrl49-screen-failure').count(),0);
  if (process.env.CTRL49_SCREENSHOT) await card.getByTestId('ctrl49-screen-canvas').screenshot({path:process.env.CTRL49_SCREENSHOT+'graphic.png'});

  // The rest of the firmware's Lua surface, through the real runtime: padding and the font table,
  // draw_system_text, clear_errors, asset_get_valid, and the note hook (hook 2 calls note(args)).
  const surface = await page.evaluate(async () => {
    const { createCtrl49Screen } = await import('/src/CE_Application/screen/ctrl49Runtime.js');
    const canvas = Object.assign(document.createElement('canvas'), { width: 480, height: 272 });
    const lua = `
      local T = text_data.new()
      local heard = -1
      function init(args)
        text_data.set(T, { text = "PADDED", color = 0xFFFFFFFF, font = 2, font_size = 30,
          just_hor = 0, just_ver = 0, padding_hor = 40, padding_ver = 20, bk_color = 0xFF203040,
          border_color = 0xFFFF9408, border_width_left = 2, border_width_top = 2,
          border_width_right = 2, border_width_bottom = 2 })
        set_hook_enabled(2, 1)
      end
      function note(args) heard = get_byte(args, 1) end
      function draw(args)
        clear_errors()
        draw_rect(0, 0, 480, 272, 0xFF000000)
        draw_text(T, 0, 0, 480, 100)
        draw_system_text(T)
        if asset_get_valid(0x0200) then draw_rect(0, 260, 10, 10, 0xFF00FF00) end
        if heard == 60 then draw_rect(470, 260, 10, 10, 0xFFFF0000) end
      end`;
    const screen = await createCtrl49Screen(canvas, { lua, assets: {} });
    screen.call('init', []);
    const listened = screen.note(0x90, 60, 100);
    screen.call('draw', []);
    const px = (x, y) => [...canvas.getContext('2d').getImageData(x, y, 1, 1).data];
    screen.dispose();
    return { listened, border: px(1, 50), fill: px(20, 50), inset: px(30, 10), heard: px(475, 265), noAsset: px(5, 265) };
  });
  // The real HoSTage page's performance extras: beat dots from bytes 9..11, and held notes from
  // the note hook, drawn as a strip along the bottom.
  const pagePath = fileURLToPath(new URL('../../../tools/ctrl49/Hostage_MultiKnob.lua', import.meta.url)).split('\\').join('/');
  const perf = await page.evaluate(async (luaPath) => {
    const { createCtrl49Screen } = await import('/src/CE_Application/screen/ctrl49Runtime.js');
    const lua = (await import(`/@fs/${luaPath.replace(/^\//, '')}?raw`).catch(() => null))?.default;
    if (!lua) return { skipped: true };
    const canvas = Object.assign(document.createElement('canvas'), { width: 480, height: 272 });
    const screen = await createCtrl49Screen(canvas, { lua, assets: {} });
    const labels = [5, 62, 32, 49, 46, 49, 0, 0, 0, 0, 0, 0, 0, 0];   // "> 1.1" and no clips
    const px = (x, y) => [...canvas.getContext('2d').getImageData(x, y, 1, 1).data].slice(0, 3);
    screen.call('init', []);
    screen.call('set_mode', [1]);
    screen.call('set_labels', labels);
    screen.call('set_values', [0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 4]);   // performance, beat 1 of 4
    const heard = screen.note(0x90, 60, 110);
    screen.call('draw', []);
    const beatOne = px(470 - 4 * 11 + 2, 15), beatTwo = px(470 - 3 * 11 + 2, 15);
    const noteAt = px(Math.floor((60 - 36) * (480 / 61)) + 1, 260);
    screen.note(0x80, 60, 0);
    screen.call('set_values', [0, 0, 0, 0, 0, 0, 0, 0, 0]);         // a control page's nine bytes
    screen.call('draw', []);
    const noDotsOnControlPage = px(470 - 4 * 11 + 2, 15);
    screen.dispose();
    return { heard, beatOne, beatTwo, noteAt, noDotsOnControlPage };
  }, pagePath);
  assert.ok(!perf.skipped, 'the HoSTage page was loaded for the performance check');
  {
    assert.equal(perf.heard, true, 'the HoSTage page turns the note hook on');
    assert.deepEqual(perf.beatOne, [255, 148, 8], 'beat one of the bar is lit orange');
    assert.deepEqual(perf.beatTwo, [89, 98, 115], 'the other beats are dim');
    assert.deepEqual(perf.noteAt, [255, 148, 8], 'a held note shows in the strip, orange when played hard');
    assert.notDeepEqual(perf.noDotsOnControlPage, [89, 98, 115], 'a control page draws no beat dots');
  }

  assert.equal(surface.listened, true, 'a page that enabled hook 2 hears notes');
  assert.deepEqual(surface.heard.slice(0, 3), [255, 0, 0], 'and its note() saw note 60');
  assert.deepEqual(surface.border.slice(0, 3), [255, 148, 8], 'text borders draw in border_color');
  assert.deepEqual(surface.fill.slice(0, 3), [32, 48, 64], 'bk_color fills the text box');
  assert.deepEqual(surface.noAsset.slice(0, 3), [0, 0, 0], 'asset_get_valid is false for an asset never uploaded');

  assert.deepEqual(errors, [], 'no uncaught page errors');
  console.log('ctrl49Screen: every scene runs the embedded page and draws, in the preview and in HoSTage');
} finally {
  await browser.close();
  await server.close();
}
