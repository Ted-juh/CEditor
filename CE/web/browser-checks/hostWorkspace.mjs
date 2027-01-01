// The HoSTage workspace itself, in a real browser: the dock between the rack and the part editor
// has a visible grip that resizes it, and every text field selects all its text on click.
import { createServer } from 'vite';
import { chromium } from 'playwright-core';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { chromiumLaunchOptions, DEV_SERVER_FIRST_LOAD_MS } from './chromiumLaunch.mjs';

const server = await createServer({
  configFile: fileURLToPath(new URL('../vite.config.js', import.meta.url)),
  root: fileURLToPath(new URL('..', import.meta.url)),
  cacheDir: fileURLToPath(new URL('../node_modules/.vite-host-workspace-check', import.meta.url)),
  optimizeDeps: { entries: ['host.html'] },
  server: { host: '127.0.0.1', port: 18773, strictPort: true },
  logLevel: 'error',
});
await server.listen();
const browser = await chromium.launch(chromiumLaunchOptions({ channel: 'msedge' }));

try {
  const page = await browser.newPage({ viewport: { width: 1400, height: 1400 } });
  page.setDefaultTimeout(20000);
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await page.goto(`http://127.0.0.1:${server.httpServer.address().port}/host.html`, { timeout: DEV_SERVER_FIRST_LOAD_MS });
  await page.getByRole('button', { name: 'Rack', exact: true }).first().click();

  await page.evaluate(async () => {
    const s = await import('/src/CE_Application/stores/instrumentHost.js');
    s.addLiveInput();
  });
  await page.getByTestId('host-utility-devices').click();
  await page.evaluate(async()=>{
    const {hostAudioDevices}=await import('/src/CE_Application/stores/instrumentHost.js');
    hostAudioDevices.update(d=>({...d,outputs:['M-Track'],current:'M-Track',listenDevices:[{name:'usb.wireless',label:'Wireless headphones'}]}));
  });
  const phones=page.getByRole('combobox',{name:/Headphone Listen output/});
  await phones.selectOption({label:'Wireless headphones'});
  await page.getByText('Headphone output connected',{exact:true}).waitFor();
  assert.equal(await phones.inputValue(),'device:usb.wireless');
  assert.equal(await page.getByRole('option',{name:'M-Track',exact:true}).evaluate(o=>o.selected),true);
  await phones.selectOption({label:'Unassigned'});
  assert.equal(await phones.inputValue(),'-1');

  await page.evaluate(async()=>{
    const {hostLineCheck}=await import('/src/CE_Application/stores/instrumentHost.js');
    hostLineCheck.set({active:true,index:0,passed:0,confirmMain:true,rows:[
      {kind:'Output',name:'Main PA',peak:0,mapped:true,status:'Pending',identified:false}]});
  });
  await page.getByRole('button',{name:'Play tone on main outputs'}).waitFor();
  assert.equal(await page.getByRole('button',{name:'Heard it · OK'}).isEnabled(),false);
  await page.evaluate(async()=>{
    const {hostLineCheck}=await import('/src/CE_Application/stores/instrumentHost.js');
    hostLineCheck.set({active:false,index:0,rows:[]});
  });
  const mapInputs = page.getByRole('button',{name:'Map connections…'});
  assert.equal(await mapInputs.getAttribute('aria-expanded'),'false');
  await mapInputs.click();
  await page.evaluate(async () => {
    const {hostAudioDevices} = await import('/src/CE_Application/stores/instrumentHost.js');
    hostAudioDevices.update(d=>({...d,availableOutputPairs:2}));
  });
  const mainOutput = page.getByLabel('Output connection name 1',{exact:true});
  const mainRow = mainOutput.locator('xpath=../..');
  await mainOutput.fill('PA speakers');
  await mainRow.getByRole('button',{name:'Apply',exact:true}).click();
  await mainRow.getByRole('button',{name:'Identify',exact:true}).click();
  await mainRow.getByRole('button',{name:'Play tone on main outputs'}).waitFor();
  await mainRow.getByRole('button',{name:'Cancel',exact:true}).click();
  const nameField = page.getByLabel('Connection name',{exact:true}).last();
  await nameField.fill('Vocal mic');
  await page.getByLabel('Interface input',{exact:true}).last().selectOption({label:'Not mapped'});
  await nameField.locator('xpath=../..').getByRole('button',{name:'Apply',exact:true}).click();
  await page.waitForFunction(async () => {
    const s = await import('/src/CE_Application/stores/instrumentHost.js');
    let ok = false;
    s.hostState.subscribe(st => { ok = st.rack.parts.some(p=>p.inputConnection==='Vocal mic' && p.audioReturnChannel===-1); })();
    return ok;
  });
  await page.getByTestId('host-utility-close').click();
  await page.evaluate(async () => {
    const s = await import('/src/CE_Application/stores/instrumentHost.js');
    let id;
    s.hostState.subscribe(st=>{id=st.rack.parts.find(p=>p.inputConnection==='Vocal mic')?.partId;})();
    s.removeRackPart(id);
  });
  await page.getByTestId('host-workspace-practice').click();
  const practice = page.getByTestId('host-primary-practice');
  await practice.getByText(/Choose a MIDI or MusicXML song/).waitFor();
  await page.evaluate(async () => {
    const {hostPractice} = await import('/src/CE_Application/stores/instrumentHost.js');
    hostPractice.set({song:{title:'Piano exercise',end:4,bars:[[0,'1']],
      tracks:[{id:'rh',name:'Treble',notes:[[0,1,64,80,1,2]]}]},
      beat:0,bar:0,next:[64],completed:0,options:{tempo:100,split:60,rigLevel:100,
      hands:'both',maps:[{id:'rh',role:'right'}],first:0,last:0,countIn:0}});
  });
  // The tracks open with the song, their button counting them; who plays one is a row of radios.
  assert.equal(await practice.getByRole('button',{name:'Tracks (1)',exact:true}).getAttribute('aria-expanded'),'true');
  assert.ok(await practice.getByRole('radio',{name:'Treble · Right hand',exact:true}).isChecked());
  assert.equal(await practice.getByRole('radio',{name:'Treble · Left hand',exact:true}).isChecked(),false);
  await practice.getByRole('heading',{name:'Piano exercise'}).waitFor();
  assert.ok((await practice.locator('canvas').boundingBox()).width > 100);
  await page.getByTestId('host-workspace-rack').click();

  // The dock: a grip you can see, which drags the editor taller.
  await page.keyboard.press('Control+k');
  const palette = page.getByRole('dialog', {name:'HoSTage commands'});
  await palette.getByRole('combobox').fill('tempo 96');
  await palette.getByRole('option', {name:/Tempo 96 BPM/}).waitFor();
  await page.keyboard.press('Enter');
  await page.locator('dialog[aria-label="HoSTage commands"]').waitFor({state:'detached'});
  await page.keyboard.press('Control+k');
  assert.match(await palette.getByRole('option').first().textContent(), /Tempo 96 BPM/);
  await palette.getByRole('combobox').fill('tempo 120');
  await page.keyboard.press('Enter');
  await page.locator('dialog[aria-label="HoSTage commands"]').waitFor({state:'detached'});
  const dock = page.getByTestId('host-dock');
  const grip = dock.getByRole('separator', { name: 'Resize the dock' });
  const gripBg = await grip.evaluate((el) => getComputedStyle(el).backgroundColor);
  assert.notEqual(gripBg, 'rgba(0, 0, 0, 0)', 'the grip is visible, not a transparent strip');
  await page.getByTestId('dock-tab-zone').click();
  const before = (await dock.boundingBox()).height;
  const g = await grip.boundingBox();
  await page.mouse.move(g.x + g.width / 2, g.y + g.height / 2);
  await page.mouse.down();
  // In steps, with a pause: a state push mid-drag used to re-fit the dock and snap it back.
  for (let i = 1; i <= 10; i++) { await page.mouse.move(g.x + g.width / 2, g.y - 50 * i); await page.waitForTimeout(60); }
  await page.mouse.up();
  const after = (await dock.boundingBox()).height;
  assert.ok(after > before + 300, `dragging the grip up gives the editor room (${before} -> ${after})`);
  assert.ok(after > 600, 'past the old 520 px cap, in a tall window');

  // Select all on click, anywhere in HoSTage.
  await page.getByTestId('dock-tab-sounds').click();
  const reference = page.getByLabel('Reference recording');
  const frames = 44100;
  const wav = Buffer.alloc(44 + frames*2);
  wav.write('RIFF',0); wav.writeUInt32LE(wav.length-8,4); wav.write('WAVEfmt ',8);
  wav.writeUInt32LE(16,16); wav.writeUInt16LE(1,20); wav.writeUInt16LE(1,22);
  wav.writeUInt32LE(44100,24); wav.writeUInt32LE(88200,28); wav.writeUInt16LE(2,32);
  wav.writeUInt16LE(16,34); wav.write('data',36); wav.writeUInt32LE(frames*2,40);
  for(let i=0;i<frames;i++) wav.writeInt16LE(Math.round(14000*Math.sin(i*.02)),44+2*i);
  await reference.setInputFiles({name:'reference.wav',mimeType:'audio/wav',buffer:wav});
  const waveform = page.getByRole('img',{name:/Recording waveform/});
  await waveform.waitFor();
  await page.getByLabel('start (s)',{exact:true}).fill('0.20');
  await page.getByLabel('start (s)',{exact:true}).press('Tab');
  await page.getByRole('button',{name:'Find matches',exact:true}).click();
  await page.getByText('Recording analysis requires the HoSTage audio engine.').waitFor();
  await reference.locator('..').getByRole('button',{name:'Close',exact:true}).click();
  const search = page.getByPlaceholder(/Search sounds/);
  await search.fill('warm pad');
  await page.getByTestId('dock-tab-zone').click();
  await page.getByTestId('dock-tab-sounds').click();
  await search.click();
  const selected = await search.evaluate((el) => [el.selectionStart, el.selectionEnd, el.value.length]);
  assert.deepEqual(selected, [0, 8, 8], 'clicking a text field selects all of it');
  await search.click();
  const caret = await search.evaluate((el) => el.selectionEnd - el.selectionStart);
  assert.equal(caret, 0, 'a second click places the caret, as usual');

  const state = () => page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let value; store.hostState.subscribe((v) => { value = v; })();
    return value;
  });

  await page.getByTestId('dock-tab-chain').click();
  const chain = page.getByRole('navigation', {name:'Part signal chain'});
  await chain.getByRole('button', {name:/^Level/}).click();
  await page.getByTestId('chain-level').waitFor();
  await chain.getByTitle('Add a note module').click();
  await page.locator('[data-module-type=echo]').waitFor();
  await chain.getByTitle('Add an effect').click();
  await page.locator('[data-effect-class]').first().click();
  await page.getByTestId('dock-tab-sounds').click();
  // The rack row names the part's effects: the light switches one, the name opens it in Chain.
  const rowEffect = page.getByTestId('part-effect').first();
  await rowEffect.getByRole('switch', {checked:true}).click();
  await rowEffect.getByRole('switch', {checked:false}).waitFor();
  await rowEffect.getByRole('button').click();
  await page.getByTestId('chain-effect').first().locator('.selected, [aria-pressed=true]').first().waitFor();
  await page.getByTestId('dock-tab-sounds').click();

  await page.getByTestId('host-utility-appearance').click();
  const programSwatches = page.getByRole('group',{name:'HoSTage window'});
  const stageSwatches = page.getByRole('group',{name:'Stage screen'});
  await programSwatches.getByRole('button',{name:'Walnut 1971'}).click();
  await stageSwatches.getByRole('button',{name:'Swiss Flat 2011'}).click();
  assert.equal(await page.getByTestId('instrument-host-workspace').getAttribute('data-skin'),'13');
  assert.equal(await stageSwatches.getByRole('button',{name:'Swiss Flat 2011'}).getAttribute('aria-pressed'),'true');
  await programSwatches.getByRole('button',{name:'HoSTage Classic'}).click();
  await stageSwatches.getByRole('button',{name:'Follow HoSTage'}).click();
  await page.getByTestId('host-utility-close').click();
  // Transport: drag-or-type tempo, tap tempo, beats per bar and the beat unit as toggles.
  const tempo = page.getByTestId('host-tempo');
  await tempo.press('ArrowUp');
  assert.equal((await state()).performance.transport.tempo, 121, 'the tempo steps with the arrow keys');
  await tempo.press('Shift+ArrowUp');
  assert.equal((await state()).performance.transport.tempo, 121.1, 'and in tenths with Shift');
  await tempo.click();
  await page.keyboard.type('98');
  await page.keyboard.press('Enter');
  assert.equal((await state()).performance.transport.tempo, 98, 'or is typed');
  const tap = page.getByTestId('host-tap-tempo');
  // The tempo is the mean gap of the taps as the page took them. Four clicks sent half a second apart
  // reached a busy runner nearer 600 ms apart (CI read 99.2, 2026-12-10), so the page's own times of
  // the taps say what it should be.
  await page.evaluate(() => {
    window.__ceTaps = [];
    document.querySelector('[data-testid="host-tap-tempo"]').addEventListener('click', () => window.__ceTaps.push(performance.now()), true);
  });
  for (let i = 0; i < 4; i++) { await tap.click(); await page.waitForTimeout(500); }
  const tapped = (await state()).performance.transport.tempo;
  const taps = await page.evaluate(() => window.__ceTaps);
  const fromTaps = Math.round(600000 / ((taps.at(-1) - taps[0]) / (taps.length - 1))) / 10;
  assert.ok(taps.length === 4 && taps.slice(1).every((at, i) => at - taps[i] < 2500), `four taps: ${taps.map((at) => Math.round(at)).join(' ')}`);
  assert.ok(Math.abs(tapped - fromTaps) <= 0.2 && tapped > 60 && tapped < 125, `four taps about half a second apart set the tempo their gaps make: ${tapped}, from ${fromTaps}`);
  await page.getByTestId('host-ts-denominator').press('ArrowUp');
  // The command area is aligned to the end, so when it is too wide it runs left, under Build and
  // Stage, where the scroll width does not see it. Measure that too.
  for (const width of [1280, 1200, 1121]) {
    await page.setViewportSize({ width, height: 1400 });
    const header = await page.locator('.host-header').evaluate((el) => {
      const mode = el.querySelector('.host-mode').getBoundingClientRect();
      const first = el.querySelector('.host-command-area').firstElementChild.getBoundingClientRect();
      const apart = first.left >= mode.right || first.top >= mode.bottom;
      return { scroll: el.scrollWidth, client: el.clientWidth, apart };
    });
    assert.ok(header.scroll <= header.client, `the header fits a ${width} px window (${header.scroll} > ${header.client})`);
    assert.ok(header.apart, `at ${width} px, Undo does not sit on top of Build and Stage`);
  }
  await page.setViewportSize({ width: 1400, height: 1400 });
  await page.getByTestId('host-ts-numerator').press('ArrowUp');
  const ts = (await state()).performance.transport;
  assert.deepEqual([ts.numerator, ts.denominator], [5, 8], 'beats per bar and the beat unit');
  assert.equal(await page.getByTestId('host-beat-dots').locator('i').count(), 5, 'one beat dot per beat');

  // Params: bars you drag, numbers you click to type, and where each parameter sits.
  await page.getByTestId('dock-tab-params').click();
  const params = page.getByTestId('host-parameters');
  await params.getByRole('button', { name: /Filter/ }).click().catch(() => {});
  const cutoff = params.getByRole('slider', { name: 'Cutoff' });
  await cutoff.waitFor();
  await params.getByRole('button',{name:'Learn macro',exact:true}).click();
  const learner = page.getByRole('group',{name:'Learning macro'});
  const initial = Number(await cutoff.getAttribute('aria-valuenow'));
  const learnBox = await cutoff.boundingBox();
  await page.mouse.move(learnBox.x+learnBox.width/2,learnBox.y+learnBox.height/2);
  await page.mouse.down();
  await page.mouse.move(learnBox.x+learnBox.width*.72,learnBox.y+learnBox.height/2,{steps:5});
  await page.mouse.up();
  await learner.getByText(/Cutoff/).waitFor();
  await learner.getByRole('button',{name:'Cancel'}).click();
  assert.equal(Number(await cutoff.getAttribute('aria-valuenow')),initial,'cancel restores the learned knob');
  const wheel = params.getByRole('button', { name: 'Mod wheel', exact: true });
  async function dragSource(source, target) {
    await source.scrollIntoViewIfNeeded();
    await target.scrollIntoViewIfNeeded();
    const from = await source.boundingBox();
    const to = await target.boundingBox();
    await page.mouse.move(from.x + from.width / 2, from.y + from.height / 2);
    await page.mouse.down();
    await page.mouse.move(from.x + from.width / 2 + 8, from.y + from.height / 2, {steps: 3});
    await page.mouse.move(to.x + to.width / 2, to.y + to.height / 2, {steps: 12});
    await page.mouse.move(to.x + to.width / 2 + 2, to.y + to.height / 2);
    await page.mouse.up();
  }
  await dragSource(wheel, cutoff);
  const depth = params.getByRole('button', { name: 'Depth MW on Cutoff' });
  await depth.waitFor();
  assert.match(await depth.innerText(), /25%/);
  await dragSource(params.getByRole('button', { name: 'Velocity', exact: true }), cutoff);
  const velocityDepth = params.getByRole('button', { name: 'Depth VEL on Cutoff' });
  await velocityDepth.waitFor();
  const ring = await depth.boundingBox();
  await page.mouse.move(ring.x + 4, ring.y + 4);
  await page.mouse.down();
  await page.mouse.move(ring.x + 4, ring.y + 64, {steps: 4});
  await page.mouse.up();
  assert.ok((await state()).rack.modulationRoutes.some(r => r.sourceType === 'modWheel' && r.amount < 0));
  await depth.dblclick();
  await depth.waitFor({state: 'detached'});
  await velocityDepth.dblclick();
  await velocityDepth.waitFor({state: 'detached'});
  // The bar is measured and then pressed where it was measured. The dock has just changed tab and
  // may still be laying out, and a press aimed at where the bar was a moment ago lands on nothing:
  // the value then never moves, which is how this failed in two full runs out of three and never on
  // its own. So wait until two looks a moment apart find it in the same place.
  let cbox = await cutoff.boundingBox();
  for (let i = 0; i < 20; i += 1) {
    await page.waitForTimeout(100);
    const again = await cutoff.boundingBox();
    const still = again.x === cbox.x && again.y === cbox.y && again.width === cbox.width;
    cbox = again;
    if (still) break;
  }
  await page.mouse.move(cbox.x + cbox.width / 2, cbox.y + cbox.height / 2);
  await page.mouse.down();
  await page.mouse.move(cbox.x + cbox.width / 2 + cbox.width * 0.3, cbox.y + cbox.height / 2, { steps: 6 });
  await page.mouse.up();
  // Let go, the bar shows the value the host answers with (ParamBar's `value`), not its own: until
  // the answer comes it reads the old one, which on a loaded machine is still there when read.
  await page.waitForFunction((el) => Number(el.getAttribute('aria-valuenow')) > 0.7, await cutoff.elementHandle(), { timeout: 5000 })
    .catch(() => {});
  await page.getByRole('button', {name:'Mark',exact:true}).click();
  const markedCutoff = Number(await cutoff.getAttribute('aria-valuenow'));
  await cutoff.dblclick();
  const compare = page.getByRole('button', {name:'Hold to compare', exact:true});
  await compare.focus();
  await page.keyboard.down('Backquote');
  await page.getByText('Changed since Mark', {exact:true}).waitFor();
  assert.equal(Number(await cutoff.getAttribute('aria-valuenow')),markedCutoff);
  await page.keyboard.up('Backquote');
  assert.equal(Number(await cutoff.getAttribute('aria-valuenow')),0.5);
  const compareBox = await compare.boundingBox();
  await page.mouse.move(compareBox.x + 5, compareBox.y + 5);
  await page.mouse.down();
  await page.getByText('Changed since Mark', {exact:true}).waitFor();
  await page.evaluate(() => window.dispatchEvent(new Event('blur')));
  await page.mouse.up();
  assert.equal(Number(await cutoff.getAttribute('aria-valuenow')),0.5, 'leaving the window releases a held comparison');
  assert.ok(markedCutoff > 0.7, 'dragging the parameter bar raises cutoff before marking');
  await params.getByTestId('param-bar-value').first().click();
  assert.equal(await params.getByLabel('Type a value for Cutoff').count(), 1, 'one click on the number opens typing');
  await page.keyboard.press('Escape');

  // Zone: the range on a keyboard, the velocity band, channel and transpose.
  await page.getByTestId('dock-tab-zone').click();
  const zone = page.getByTestId('host-zone');
  const keys = zone.getByTestId('zone-keys');
  const kbox = await keys.boundingBox();
  const low = zone.getByTestId('zone-low');
  const lbox = await low.boundingBox();
  await page.mouse.move(lbox.x + lbox.width / 2, lbox.y + lbox.height / 2);
  await page.mouse.down();
  await page.mouse.move(kbox.x + kbox.width * 0.4, lbox.y + lbox.height / 2, { steps: 8 });
  await page.mouse.up();
  const part0 = () => state().then((st) => st.rack.parts[0]);
  const afterLow = await part0();
  assert.ok(afterLow.keyLow > 40 && afterLow.keyLow < 60, `dragging the low edge sets the lowest key (${afterLow.keyLow})`);
  const vhigh = zone.getByTestId('zone-vel-high');
  const vbox = await vhigh.boundingBox();
  const vtrack = await zone.getByTestId('zone-velocity').boundingBox();
  await page.mouse.move(vbox.x + vbox.width / 2, vbox.y + vbox.height / 2);
  await page.mouse.down();
  await page.mouse.move(vtrack.x + vtrack.width * 0.5, vbox.y + vbox.height / 2, { steps: 6 });
  await page.mouse.up();
  const afterVel = await part0();
  assert.ok(afterVel.velocityHigh > 55 && afterVel.velocityHigh < 72, `the velocity band's top edge drags (${afterVel.velocityHigh})`);
  await zone.getByTestId('zone-channel').press('ArrowUp');
  await zone.getByTestId('zone-transpose').press('ArrowDown');
  const afterRules = await part0();
  assert.deepEqual([afterRules.channel, afterRules.transpose], [1, -1], 'channel and transpose step');
  assert.match(await zone.getByTestId('zone-summary').innerText(), /channel 1 · -1 st/);
  await zone.getByTestId('zone-all').click();
  assert.equal((await part0()).keyLow, 0, '"every key" puts the range back');

  // Part rows: the level in dB, the pan as a knob that a double-click centres.
  const partRow = page.locator('[data-testid=part-volume]').first();
  await partRow.click();
  await page.keyboard.type('-6');
  await page.keyboard.press('Enter');
  const vol = (await part0()).volume;
  assert.ok(Math.abs(vol - 0.501) < 0.01, `typing -6 dB sets half the level (${vol})`);
  const pan = page.getByTestId('part-pan').first();
  await pan.press('ArrowRight');
  await pan.press('ArrowRight');
  assert.ok((await part0()).pan > 0, 'the pan knob turns');
  await pan.dblclick();
  assert.equal((await part0()).pan, 0, 'and a double-click centres it');

  // Mixer: pan and sends as knobs.
  await page.getByRole('button', { name: 'Mixer', exact: true }).first().click();
  // A strip lists its part's effects, and a light there is the same switch as everywhere.
  const stripEffect = page.getByTestId('mixer-part-strip').first().getByTestId('strip-effect').first();
  const wasOn = await stripEffect.getByRole('switch').getAttribute('aria-checked') === 'true';
  await stripEffect.getByRole('switch').click();
  await stripEffect.getByRole('switch', {checked:!wasOn}).waitFor();
  const mixerPan = page.getByTestId('mixer-pan').first();
  await mixerPan.press('ArrowLeft');
  assert.ok((await part0()).pan < 0, 'the mixer pan knob turns');
  await mixerPan.dblclick();
  assert.equal((await part0()).pan, 0);

  // Macros and returns: the macro is a knob, each target a band whose ends you drag.
  await page.getByRole('button', { name: 'Rack', exact: true }).first().click();
  await page.getByTestId('dock-tab-macros').click();
  await page.getByTestId('host-add-macro').click();
  const macroId = (await state()).rack.macros.at(-1).macroId;
  const partId = (await state()).rack.parts[0].partId;
  await page.evaluate(async ([id, part]) => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.addMacroTarget(id, part, 'cutoff');
  }, [macroId, partId]);
  const macro = async () => (await state()).rack.macros.find((m) => m.macroId === macroId);
  const band = page.getByTestId('macro-band').last();
  await band.scrollIntoViewIfNeeded();
  const track = await band.locator('.track').boundingBox();
  const start = await band.getByTestId('macro-band-start').boundingBox();
  await page.mouse.move(start.x + start.width / 2, start.y + start.height / 2);
  await page.mouse.down();
  await page.mouse.move(track.x + track.width * 0.3, start.y + start.height / 2, { steps: 6 });
  await page.mouse.up();
  assert.ok(Math.abs((await macro()).targets[0].rangeMin - 0.3) < 0.03, 'dragging the start end sets where the macro at 0 puts it');
  const end = await band.getByTestId('macro-band-end').boundingBox();
  await page.mouse.move(end.x + end.width / 2, end.y + end.height / 2);
  await page.mouse.down();
  await page.mouse.move(track.x + track.width * 0.1, end.y + end.height / 2, { steps: 8 });
  await page.mouse.up();
  const reversed = (await macro()).targets[0];
  assert.equal(reversed.inverted, true, 'dragging the ends past each other reverses the target');
  assert.ok(reversed.rangeMin < 0.15 && reversed.rangeMax > 0.25, `and keeps both ends (${reversed.rangeMin}-${reversed.rangeMax})`);
  assert.match(await band.innerText(), /reversed/);
  await band.locator('..').getByRole('button',{name:'Show the range'}).click();
  const showRange = page.getByRole('group',{name:'Show the range'});
  await showRange.getByRole('button',{name:'Next'}).click();
  await showRange.getByRole('button',{name:'Done'}).click();
  assert.equal((await macro()).targets[0].rangeMin,(await macro()).targets[0].rangeMax,'taking both endpoints at the same position produces a fixed range');
  if (process.env.HOST_SCREENSHOTS) await page.getByTestId('host-macros').screenshot({ path: `${process.env.HOST_SCREENSHOTS}/macros.png` });
  await page.getByTestId('macro-value').getByRole('slider').press('ArrowUp');
  assert.ok((await macro()).value > 0, 'the macro knob turns');

  // Chain shows the shared chains too: a return just added opens there, and so does a bus, whose
  // effects are added, reordered, switched off and removed like a part's.
  await page.getByTestId('dock-tab-chain').click();
  const showing = page.getByLabel('Showing the chain of');
  await showing.selectOption('master');
  await page.getByTestId('chain-add-return').click();
  await showing.locator('option:checked', { hasText: 'Return' }).waitFor({ state: 'attached' });
  await page.getByRole('button', { name: /^Level/ }).click();
  const level = (await state()).rack.returns.at(-1).level;
  await page.getByRole('spinbutton', { name: 'Level', exact: true }).press('ArrowDown');
  assert.ok((await state()).rack.returns.at(-1).level < level, 'a return level goes down');

  await page.getByTestId('chain-add-bus').click();
  await showing.locator('option:checked', { hasText: 'Bus' }).waitFor({ state: 'attached' });
  const busChain = page.getByTestId('host-chain');
  const busEffects = async () => (await state()).rack.buses.at(-1).effects;
  // Wait for the state to agree rather than read it the instant after a click.
  const busNames = async (want) => {
    let names = [];
    for (let i = 0; i < 40; i += 1) {
      names = (await busEffects()).map((e) => e.pluginName);
      if (JSON.stringify(names) === JSON.stringify(want)) break;
      await page.waitForTimeout(50);
    }
    return names;
  };
  await busChain.locator('[data-effect-class="mock-reverb"]').click();
  assert.deepEqual(await busNames(['Sweet Reverb']), ['Sweet Reverb'], 'an effect is added to the bus');
  await busChain.getByRole('button', { name: 'Add an effect', exact: true }).click();
  await busChain.locator('[data-effect-class="mock-comp"]').click();
  assert.deepEqual(await busNames(['Sweet Reverb', 'Big Comp']), ['Sweet Reverb', 'Big Comp'], 'and another');
  await busChain.getByRole('button', { name: /Earlier/ }).click();
  assert.deepEqual(await busNames(['Big Comp', 'Sweet Reverb']), ['Big Comp', 'Sweet Reverb'], 'and reordered');
  await busChain.getByRole('button', { name: 'Off', exact: true }).first().click();
  assert.equal((await busEffects()).find((e) => e.pluginName === 'Big Comp').bypassed, true, 'and switched off');
  await busChain.getByRole('button', { name: 'Remove this effect', exact: true }).click();
  await busChain.getByRole('button', { name: 'Confirm: Remove this effect', exact: true }).click();
  assert.deepEqual(await busNames(['Sweet Reverb']), ['Sweet Reverb'], 'and removed, after the second click');

  // Try as player: the editor runs its show the way a player will. Making pages, describing a
  // controller and the Project utility go; playing stays; and all of it comes back.
  const tryPlayer = page.getByTestId('host-try-player');
  const addPage = page.getByTestId('host-add-page');
  // The control pages are in the plug-in column, which stays shut until Plug-ins opens it.
  if (!(await addPage.isVisible())) await page.getByTestId('sounds-show-plugins').click();
  await addPage.scrollIntoViewIfNeeded();
  await addPage.click();
  const pageCount = async () => (await state()).rack.pages.length;
  const made = await pageCount();
  assert.ok(made >= 1, 'the editor makes a control page');
  await tryPlayer.click();
  assert.equal(await tryPlayer.innerText(), 'Back to editor');
  assert.equal((await state()).player, true);
  assert.equal(await addPage.count(), 0, 'trying the player, the rack offers no + Page');
  assert.equal(await page.getByTestId('host-utility-project').count(), 0, 'and no Project utility');
  await page.getByTestId('host-workspace-controller').click();
  await page.getByTestId('surface-page').waitFor();
  for (const id of ['surface-describe', 'surface-page-add', 'surface-page-auto', 'surface-page-remove', 'surface-parameters']) {
    assert.equal(await page.getByTestId(id).count(), 0, `the controller hides ${id} in a player`);
  }
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.addControlPage();
  });
  assert.equal(await pageCount(), made, 'a page asked for anyway is refused');
  const refusal = await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let value; store.hostLastError.subscribe((v) => { value = v; })();
    return value;
  });
  assert.match(refusal, /made in the HoSTage editor/, 'and says where pages are made');
  await page.getByTestId('host-try-player').click();
  assert.equal((await state()).player, false);
  await page.getByTestId('surface-describe').waitFor();
  assert.equal(await page.getByTestId('host-utility-project').count(), 1, 'back in the editor, everything returns');

  await page.getByRole('button',{name:'Page from touched controls…'}).click();
  const pageBuilder = page.getByRole('region',{name:'Page from touched controls'});
  await pageBuilder.getByRole('checkbox').first().waitFor();
  const checked = pageBuilder.locator('input:checked');
  assert.ok(await checked.count()>0 && await checked.count()<=8);
  await pageBuilder.getByLabel('New control page name').fill('Touched on stage');
  await pageBuilder.getByRole('button',{name:'Make the page',exact:true}).click();
  await pageBuilder.waitFor({state:'detached'});
  assert.equal((await state()).rack.pages.at(-1).name,'Touched on stage');

  // Shows: the rig saved with everything its songs need, changed, gone back to, and switched.
  await page.getByTestId('host-utility-shows').click();
  await page.getByTestId('host-shows-panel').waitFor();
  assert.ok(await page.getByTestId('show-import').isDisabled(), 'importing a file is the host\'s, not the preview\'s');
  await page.getByTestId('show-new-name').fill('Friday: Paradiso');
  await page.getByTestId('show-save-as').click();
  assert.equal(await page.getByTestId('show-current-name').innerText(), 'Friday: Paradiso');
  await page.getByText('Gig history',{exact:true}).click();
  await page.getByLabel('Gig name').fill('Friday night');
  await page.getByRole('button',{name:'Keep gig snapshot'}).click();
  await page.getByText('Friday night',{exact:true}).waitFor();
  await page.getByRole('button',{name:'Compare with current rig'}).click();
  await page.getByText('No changes found.',{exact:true}).waitFor();
  const partCount = async () => (await state()).rack.parts.length;
  const addPartFromStore = () => page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.addRackPart();
  });
  const savedParts = await partCount();
  await addPartFromStore();
  await page.getByTestId('show-changed').waitFor();
  const revert = page.getByTestId('show-revert');
  await revert.click();
  assert.equal(await partCount(), savedParts + 1, 'Back to the show asks before it throws changes away');
  await revert.click();
  assert.equal(await partCount(), savedParts, 'and on the second click it does');
  assert.equal(await page.getByTestId('show-changed').count(), 0);

  await page.getByTestId('show-new-name').fill('Rehearsal');
  await page.getByTestId('show-save-as').click();
  assert.equal(await page.getByTestId('show-row').count(), 2);
  await page.getByTestId('show-row').filter({ hasText: 'Friday' }).getByTestId('show-open').click();
  assert.match(await page.getByTestId('show-current-name').innerText(), /Friday/, 'switching opens the other show');
  await addPartFromStore();
  await page.getByTestId('show-changed').waitFor();
  const openRehearsal = page.getByTestId('show-row').filter({ hasText: 'Rehearsal' }).getByTestId('show-open');
  await openRehearsal.click();
  assert.match(await page.getByTestId('show-current-name').innerText(), /Friday/,
    'opening another show over unsaved changes asks first');
  await page.getByTestId('save-first-no').click();
  assert.equal(await page.getByTestId('show-current-name').innerText(), 'Rehearsal');
  await page.getByTestId('show-changes-save').check();
  await addPartFromStore();
  await page.waitForTimeout(100);
  assert.equal(await page.getByTestId('show-changed').count(), 0, 'saving as it goes, the show never falls behind');
  await page.getByTestId('show-changes-keep').check();

  // Make a player: the editor's, starting from the open show. The preview has no program to
  // copy and says so; given one, the form appears, and the copying itself is the host's.
  assert.equal(await page.getByTestId('player-nothing').count(), 1, 'nothing to copy is said, not offered');
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.hostState.update((s) => ({ ...s, players: { ...s.players, standalone: true, vst3: true } }));
  });
  const createButton = page.getByTestId('player-create');
  assert.ok(await createButton.isDisabled(), 'no name, no player');
  await page.getByTestId('player-name').fill('Friday Rig');
  const ticks = page.getByTestId('player-show');
  assert.deepEqual(await ticks.evaluateAll((boxes) => boxes.map((b) => b.checked)), [false, true],
    'the open show (Rehearsal) is ticked, the other not');
  const portable = page.getByTestId('player-portable');
  assert.ok(await portable.isChecked(), 'made for a USB stick to begin with');
  await page.getByTestId('player-standalone').uncheck();
  assert.ok(await portable.isDisabled(), 'which only the standalone can be');
  await page.getByTestId('player-standalone').check();
  await createButton.click();
  assert.match(await page.locator('.host-error').innerText(), /browser preview/, 'the copying is the host\'s');
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.hostLastError.set('');
  });
  await page.getByTestId('host-try-player').click();
  assert.equal(await page.getByTestId('player-maker').count(), 0, 'and a player does not make players');
  await page.getByTestId('host-try-player').click();
  await page.getByTestId('host-utility-close').click();

  // A product in a folder of its own is asked, once, about the rig an earlier build kept in the
  // folder every product shared. The preview has no such folder, so the host's answer is set.
  // The question floats over the workspace with HoSTage's other notices: it was a row above the
  // keyboard, which dropped by its height when it was asked and came back up when it was answered.
  // Whatever comes first under the toolbar: the keyboard, or the workspace when it has none.
  const keyboardTop = () => page.evaluate(() => {
    const first = document.querySelector('[data-testid="host-keyboard"], main.primary-workspace, .rack-workspace');
    return first ? first.getBoundingClientRect().top : null;
  });
  const unasked = await keyboardTop();
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.hostState.update((s) => ({ ...s, product: { ...s.product, data: {
      ...s.product.data, legacy: 'offered', folder: '/home/me/.config/Modus Operandi/HoSTage/products/8F3A6C2E',
    } } }));
  });
  const legacyPrompt = page.getByTestId('host-legacy-prompt');
  await legacyPrompt.waitFor();
  assert.ok(unasked != null, 'the workspace shows, to be held still');
  assert.equal(await keyboardTop(), unasked, 'asking moves nothing under it');
  assert.equal(await page.getByTestId('host-notices').evaluate((el) => getComputedStyle(el).position), 'absolute');
  // Its × folds it to a chip, which opens it again.
  await page.getByTestId('host-legacy-fold').click();
  assert.equal(await legacyPrompt.count(), 0, 'folded');
  assert.match(await page.getByTestId('host-legacy-chip').innerText(), /Earlier rig: bring it over\?/);
  await page.getByTestId('host-legacy-chip').click();
  await legacyPrompt.waitFor();
  await page.getByTestId('host-legacy-adopt').click();
  assert.match(await legacyPrompt.innerText(), /Restart it to finish/, 'bringing it over waits for a restart, and says so');
  await page.getByTestId('host-legacy-fold').click();
  assert.match(await page.getByTestId('host-legacy-chip').innerText(), /restart to finish/, 'and folds while it waits');
  await page.getByTestId('host-legacy-chip').click();
  await page.getByTestId('host-legacy-decline').click();
  assert.equal(await legacyPrompt.count(), 0, 'answered, the question goes');
  assert.equal(await page.getByTestId('host-legacy-chip').count(), 0, 'chip and all');
  assert.equal(await keyboardTop(), unasked, 'and answering it moves nothing either');
  // So does total recall's question about captured patches.
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.hostPatchPrompt.set([{ partId: 'p1', patchName: 'Warm brass' }]);
  });
  const patchPrompt = page.getByTestId('host-patch-prompt');
  await patchPrompt.waitFor();
  assert.match(await patchPrompt.innerText(), /Restore a captured patch[\s\S]*Warm brass/);
  assert.equal(await keyboardTop(), unasked, 'the patch question moves nothing under it');
  await patchPrompt.getByRole('button', { name: 'Not now' }).click();
  assert.equal(await patchPrompt.count(), 0, '"Not now" puts it away');
  assert.equal(await keyboardTop(), unasked);
  await page.getByTestId('host-utility-product').click();
  assert.match(await page.getByTestId('product-data-folder').innerText(), /products\/8F3A6C2E/,
    'and the Product utility says where this product keeps its data');

  // Build product, the creator's (step 5). The preview stands in for CONspire's tab: programs to
  // build from, no Inno Setup. It says so before the button, builds the folder, and asks for a
  // Creator licence only when the build has the key.
  await page.getByTestId('host-utility-project').click();
  assert.match(await page.getByTestId('host-build-needs').innerText(), /Inno Setup 6 was not found/,
    'without Inno Setup, the installer is said to be the part it skips');
  assert.equal(await page.getByTestId('creator-licence').count(), 0, 'no licence asked for without the key');
  await page.getByTestId('host-build').click();
  assert.match(await page.getByTestId('host-build-log').innerText(), /Built as a folder/);
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.hostState.update((s) => ({ ...s, creator: { ...s.creator,
      licence: { required: true, licensed: false, licensee: '', detail: 'No Creator licence is installed.' } } }));
  });
  assert.ok(await page.getByTestId('host-build').isDisabled(), 'with the key and no licence, nothing is built');
  const installLicence = page.getByTestId('creator-licence-install');
  assert.ok(await installLicence.isDisabled(), 'nothing pasted, nothing to install');
  await page.getByTestId('creator-licence-text').fill('{"licence":{}}');
  assert.ok(await installLicence.isEnabled());
  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.hostState.update((s) => ({ ...s, creator: { ...s.creator, available: false } }));
  });
  assert.equal(await page.getByTestId('host-utility-project').count(), 0, 'a HoSTage program has no Project utility');
  assert.match(await page.getByTestId('host-build-elsewhere').innerText(), /built in HoSTage itself/,
    'and, reached anyway, says where products are made');
  await page.getByTestId('host-utility-close').click();

  await page.getByRole('button', { name: 'Rack', exact: true }).first().click();
  await page.getByRole('button', { name: '+ Audio input', exact: true }).click();
  await page.getByRole('button', {name:'Unmute input', exact:true}).click();
  await page.getByRole('button', {name:'Mute inputs', exact:true}).click();
  await page.getByRole('button', {name:'Unmute input', exact:true}).waitFor();
  await page.getByLabel('Input trim (dB)').fill('-6');
  await page.getByLabel('Input trim (dB)').press('Tab');
  assert.equal((await state()).rack.parts.at(-1).inputTrimDb, -6);
  await page.getByRole('button', {name:'Mixer',exact:true}).first().click();
  const channel = page.getByTestId('desk-channel');
  await channel.getByLabel('Four-band EQ').check();
  await channel.getByLabel('Band 2 gain').fill('6');
  await channel.getByLabel('Band 2 gain').press('Tab');
  assert.equal((await state()).rack.parts.at(-1).channelStrip.bands[1].gain,6);
  assert.notEqual(await channel.locator('polyline').getAttribute('points'),'0,48 240,48');
  await channel.getByLabel('Compressor',{exact:true}).check();
  assert.equal((await state()).rack.parts.at(-1).channelStrip.compressor,true);
  const bank = page.getByRole('combobox', {name:'Bank',exact:true});
  await bank.selectOption('Inputs');
  assert.equal(await page.getByTestId('mixer-part-strip').count(),1);
  await bank.selectOption('Parts');
  assert.equal(await channel.count(),0);
  await bank.selectOption('Inputs');
  const monitorId = await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.addReturn();
    let ret;
    store.hostState.subscribe(s => ret = s.rack.returns.at(-1))();
    store.setReturnOutput(ret.returnId,1);
    return ret.returnId;
  });
  const deskPart = (await state()).rack.parts.at(-1);
  await page.getByLabel('Faders show').selectOption(monitorId);
  await page.getByRole('button',{name:'Feedback finder'}).click();
  const finder=page.getByRole('region',{name:'Feedback finder'});
  await finder.getByText('Listening for a sustained ring…').waitFor();
  assert.equal(await finder.getByRole('button',{name:'Apply notch'}).isEnabled(),false);
  await page.evaluate(async () => {
    const s=await import('/src/CE_Application/stores/instrumentHost.js');
    s.hostState.update(state=>({...state,product:{...state.product,daw:{...state.product.daw,feedbackHz:997}}}));
  });
  await finder.getByRole('button',{name:'Apply notch'}).click();
  await finder.getByText('Active notch · 997 Hz').waitFor();
  await finder.getByRole('button',{name:'Remove notch'}).click();
  assert.equal((await state()).product.daw.feedbackNotchHz,0);
  await finder.getByRole('button',{name:'Close'}).click();
  await page.getByTestId('mixer-part-strip').locator('input.fader').press('ArrowUp');
  const changedPart = (await state()).rack.parts.at(-1);
  assert.equal(changedPart.volume,deskPart.volume);
  const monitorSend = changedPart.sends.find(send => send.returnId === monitorId);
  assert.ok(monitorSend.preFader && monitorSend.level > 0);
  await bank.selectOption('Monitor mixes');
  const monitorName=(await state()).rack.returns.find(r=>r.returnId===monitorId).name;
  await page.getByRole('button',{name:'solo '+monitorName,exact:true}).click();
  assert.equal((await state()).rack.returns.find(r=>r.returnId===monitorId).solo,true);
  await page.getByRole('button',{name:'solo '+monitorName,exact:true}).click();
  assert.equal(await page.getByTestId('mixer-part-strip').count(),0);
  await page.getByLabel('Faders show').selectOption('');
  await page.getByRole('button', {name:'Rack',exact:true}).first().click();
  await page.evaluate(async () => {
    const s=await import('/src/CE_Application/stores/instrumentHost.js');
    window.__conspire__={backend:{emitEvent:(name,payload)=>{
      if(payload.cmd==='finishPluginSwap') window.submittedSwap=payload;
    }}};
    s.hostState.update(state=>({...state,swapReview:{partId:state.rack.focusedPartId,token:'review01',from:'Old synth',to:'New synth',
      choices:[{id:'osc',name:'Oscillator'},{id:'filter',name:'Cutoff'}],
      rows:[{key:'knob',location:'Knob 1',oldId:'a',oldName:'Cutoff',quality:'Same name',checked:true,suggested:'filter'},
            {key:'pin',location:'Pin',oldId:'b',oldName:'Wave',quality:'Check guess',checked:false,suggested:'osc'}]}}));
  });
  const swap=page.getByRole('region',{name:'Review plug-in mappings'});
  assert.ok(await swap.getByLabel('Keep Knob 1').isChecked());
  assert.equal(await swap.getByLabel('Keep Pin').isChecked(),false);
  await swap.getByLabel('Keep Knob 1').uncheck();
  await swap.getByLabel('New parameter for Pin').focus();
  await swap.getByLabel('New parameter for Pin').selectOption('filter');
  await swap.getByRole('button',{name:'Keep these'}).click();
  assert.deepEqual((await page.evaluate(()=>window.submittedSwap)).matches,[{key:'pin',oldId:'b',id:'filter'}]);
  await swap.getByRole('button',{name:'Leave all unresolved'}).click();
  assert.equal((await page.evaluate(()=>window.submittedSwap)).dismiss,true);
  assert.deepEqual(errors, [], 'no uncaught page errors');
  console.log('hostWorkspace: the dock, select-all, transport, Params, Zone, part rows, mixer, macros, returns, bus effects, Try as player, shows, making a player, the data folder and Build product work as drawn');
} finally {
  await browser.close();
  await server.close();
}
