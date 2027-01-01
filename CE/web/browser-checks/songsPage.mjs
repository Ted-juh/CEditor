// The Songs page in a real browser: the set on the left, a song built from sections on a
// timeline you drag (a block to move it, its edge to change its bars), a section's own editor,
// playing a song from the top, and songs moved by dragging or with Alt+arrows.
import { createServer } from 'vite';
import { chromium } from 'playwright-core';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { chromiumLaunchOptions, DEV_SERVER_FIRST_LOAD_MS } from './chromiumLaunch.mjs';

const server = await createServer({
  configFile: fileURLToPath(new URL('../vite.config.js', import.meta.url)),
  root: fileURLToPath(new URL('..', import.meta.url)),
  cacheDir: fileURLToPath(new URL('../node_modules/.vite-songs-page-check', import.meta.url)),
  optimizeDeps: { entries: ['host.html'] },
  server: { host: '127.0.0.1', port: 18780, strictPort: true },
  logLevel: 'error',
});
await server.listen();
const browser = await chromium.launch(chromiumLaunchOptions({ channel: 'msedge' }));

try {
  const page = await browser.newPage({ viewport: { width: 1500, height: 1000 } });
  page.setDefaultTimeout(20000);
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await page.goto(`http://127.0.0.1:${server.httpServer.address().port}/host.html`, { timeout: DEV_SERVER_FIRST_LOAD_MS });
  await page.getByRole('button', { name: 'Rack', exact: true }).first().waitFor();
  const perf = () => page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let value; store.hostState.subscribe((v) => { value = v; })();
    return value.performance;
  });
  await page.evaluate(async () => {
    const s = await import('/src/CE_Application/stores/instrumentHost.js');
    s.addControlPage();
    for (const name of ['Pad', 'Keys', 'Full']) s.addScene(name);
  });
  await page.getByRole('button', { name: 'Performance', exact: true }).first().click();
  await page.getByTestId('perf-tab-setlist').click();
  const songsPage = page.getByTestId('perf-setlist');
  await songsPage.getByText('No songs yet', { exact: false }).waitFor();

  // Songs: + Song adds one and picks it for writing.
  await page.getByTestId('setlist-add-song').click();
  await page.getByTestId('setlist-add-song').click();
  assert.equal(await page.getByTestId('song-row').count(), 2);
  assert.equal(await page.getByTestId('setlist-song-name').inputValue(), 'Song 2', 'the new song is the one being written');
  await page.getByTestId('song-row').first().click();
  await page.getByTestId('setlist-song-name').fill('Glass Harbour');
  await page.getByTestId('setlist-song-name').press('Tab');
  await page.getByRole('spinbutton',{name:'Set transpose in semitones'}).press('ArrowDown');
  await page.getByRole('spinbutton',{name:'Song transpose in semitones'}).press('ArrowUp');
  const transposed=(await perf()).setlist;
  assert.equal(transposed.transpose,-1);
  assert.equal(transposed.items[0].transpose,1);
  assert.equal(transposed.items[1].transpose ?? 0,0);
  const songId = (await perf()).setlist.items[0].itemId;
  assert.equal((await perf()).setlist.items[0].name, 'Glass Harbour');

  await page.evaluate(async () => {
    const {hostAudioDevices} = await import('/src/CE_Application/stores/instrumentHost.js');
    hostAudioDevices.update(devices => ({...devices, midiOutputs:[{id:'lights',name:'Lights'}]}));
  });
  await songsPage.getByRole('button',{name:'Command sequence',exact:true}).click();
  const sequence = songsPage.getByRole('group',{name:'Command sequence',exact:true});
  await sequence.getByRole('button',{name:'+ Step'}).click();
  await sequence.getByLabel('Find command').fill('Tempo');
  await sequence.getByRole('button',{name:'Tempo Transport'}).click();
  await sequence.getByLabel('BPM').fill('106');
  await sequence.getByLabel('Run step').selectOption('afterBars');
  await sequence.getByLabel('Bars',{exact:true}).fill('2');
  await sequence.getByRole('button',{name:'Save sequence'}).click();
  const programmed = (await perf()).setlist.items[0].commandSteps;
  assert.deepEqual(programmed,[{action:'tempo',when:'afterBars',value:106,bars:2}]);
  await songsPage.getByRole('button',{name:'Command sequence · 1'}).click();
  await sequence.getByRole('button',{name:'Remove step 1'}).click();
  await page.getByTestId('song-row').nth(1).click();
  await songsPage.getByRole('button',{name:'Command sequence',exact:true}).waitFor();
  await page.getByTestId('song-row').first().click();
  assert.deepEqual((await perf()).setlist.items[0].commandSteps,programmed);
  await songsPage.getByRole('button',{name:'MIDI cues',exact:true}).click();
  const cues = songsPage.getByRole('group',{name:'MIDI cues',exact:true});
  await cues.getByRole('button',{name:'Add MIDI cue'}).click();
  await cues.getByLabel('Message').selectOption('cc');
  await cues.getByLabel('Channel').fill('9');
  await cues.getByLabel('CC number').fill('17');
  await cues.getByLabel('Value').fill('108');
  await cues.getByRole('button',{name:'Save cues'}).click();
  assert.deepEqual((await perf()).setlist.items[0].midiCues,
    [{kind:'cc',portId:'lights',portName:'Lights',channel:9,number:17,value:108}]);
  await songsPage.getByRole('button',{name:'MIDI cues · 1'}).click();
  await cues.getByRole('button',{name:'Remove MIDI cue 1'}).click();
  await cues.getByRole('button',{name:'Cancel'}).click();
  assert.equal((await perf()).setlist.items[0].midiCues.length,1,'Cancel preserves the saved lighting cue');

  await page.evaluate(async () => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    store.configureOscOutput({name:'Lyrics', host:'127.0.0.1', port:8000});
  });
  await songsPage.getByRole('button',{name:'OSC cues',exact:true}).click();
  const osc = songsPage.getByRole('group',{name:'OSC cues',exact:true});
  await osc.getByRole('button',{name:'Add OSC cue'}).click();
  await osc.getByLabel('OSC address').fill('/lyrics/song');
  await osc.getByRole('button',{name:'Add argument'}).click();
  await osc.getByLabel('Text',{exact:true}).fill('Glass Harbour');
  await osc.getByRole('button',{name:'Add argument'}).click();
  await osc.getByRole('combobox',{name:/^Argument 2/}).selectOption('i');
  await osc.getByLabel('Value',{exact:true}).fill('2');
  await osc.getByRole('button',{name:'Save OSC cues'}).click();
  assert.deepEqual((await perf()).setlist.items[0].oscCues,
    [{destination:'Lyrics', address:'/lyrics/song', types:'si', args:['Glass Harbour',2]}]);

  await page.evaluate(async id => {
    const s = await import('/src/CE_Application/stores/instrumentHost.js');
    s.setSetlistItem(id,{backing:[{asset:'0123456789abcdef0123456789abcdef.wav', name:'Stage stem.wav', start:0, end:0, loop:false}]});
  }, songId);
  const backing = songsPage.locator('details').filter({has:page.getByText('Backing files · 1',{exact:true})}).last();
  await backing.locator('summary').click();
  await backing.getByLabel('Start (s)').fill('2');
  await backing.getByLabel('End (s)').fill('1');
  await backing.getByRole('button',{name:'Apply'}).click();
  assert.equal((await perf()).setlist.items[0].backing[0].start,0,'a reversed trim stays in the form');
  await backing.getByLabel('End (s)').fill('5');
  await backing.getByLabel('Loop',{exact:true}).check();
  await backing.getByRole('button',{name:'Apply'}).click();
  const stem = (await perf()).setlist.items[0].backing[0];
  assert.deepEqual([stem.start,stem.end,stem.loop],[2,5,true]);
  await backing.getByRole('button',{name:'Remove Stage stem.wav'}).click();
  assert.equal((await perf()).setlist.items[0].backing.length,0);

  const routeId = await page.evaluate(async id => {
    const store = await import('/src/CE_Application/stores/instrumentHost.js');
    let state;
    store.hostState.subscribe(value => { state=value; })();
    const route = state.rack.parts.find(part => !part.liveInput);
    store.setSetlistItem(id,{backing:[{asset:'0123456789abcdef0123456789abcdef.mid',name:'Duo.mid',
      start:0,end:0,loop:false,trackNames:['','Melody'],trackParts:['','']}]});
    return route.partId;
  },songId);
  await backing.getByRole('combobox',{name:/Melody/}).selectOption(routeId);
  await backing.getByRole('button',{name:'Apply'}).click();
  assert.deepEqual((await perf()).setlist.items[0].backing[0].trackParts,['',routeId]);
  await backing.getByRole('button',{name:'Remove Duo.mid'}).click();

  await songsPage.locator('.library summary').click();
  const sources = songsPage.locator('.source');
  const control = sources.filter({has:page.locator('small',{hasText:/^page$/})}).first();
  // The library's sounds come from the host a moment after it opens, below its pages, and push the set
  // down when they do: a drag still under way then lets go where the song row was, and nothing is
  // dropped (CI, 2026-12-16). Wait for them, as a hand would see the list fill, before dragging from it.
  await sources.filter({has:page.locator('small',{hasText:/^sound$/})}).first().waitFor();
  await control.dragTo(page.getByTestId('song-row').first());
  assert.ok((await perf()).setlist.items[0].pageId,'dropping a control page assigns the song');
  const sound = sources.filter({has:page.locator('small',{hasText:/^sound$/})}).first();
  await sound.dragTo(page.getByTestId('song-row').first());
  const offer=songsPage.getByRole('group',{name:'Make a rig for this song'});
  await offer.getByRole('button',{name:'Cancel'}).click();
  assert.equal((await perf()).setlist.items[0].rackRecordId,'','cancel leaves the rig alone');
  await sound.dragTo(page.getByTestId('song-row').first());
  await offer.getByRole('button',{name:'Make rig'}).click();
  assert.ok((await perf()).setlist.items[0].rackRecordId,'confirming assigns the captured rig');
  const madeRig=(await perf()).setlist.items[0].rackRecordId;
  const rack=sources.filter({has:page.locator('small',{hasText:/^rack$/})}).filter({hasText:'Glass Harbour'}).first();
  await rack.dragTo(page.getByTestId('song-row').nth(1));
  assert.equal((await perf()).setlist.items[1].rackRecordId,madeRig);
  await songsPage.locator('.library summary').click();
  await page.getByTestId('perf-tab-clips').click();
  const launcher=page.getByTestId('perf-launcher');
  await launcher.locator('.library summary').click();
  await launcher.locator('.source').first().dragTo(launcher.getByTestId('launch-scene').nth(1));
  const assignedScenes=(await perf()).scenes;
  assert.equal(assignedScenes[1].pageId,(await perf()).setlist.items[0].pageId);
  assert.equal(assignedScenes[0].pageId,'','the other scene keeps its binding');
  await page.getByTestId('perf-tab-setlist').click();
  await page.getByTestId('song-row').first().click();

  // Sections from scenes, drawn to scale.
  for (const scene of ['Pad', 'Keys', 'Full']) await page.getByTestId('song-add-section').selectOption({ label: scene });
  const sections = async () => (await perf()).setlist.items[0].sections;
  assert.deepEqual((await sections()).map((s) => s.sceneName), ['Pad', 'Keys', 'Full']);
  assert.deepEqual((await sections()).map((s) => s.bars), [8, 8, 8], 'a new section is eight bars');
  const blocks = page.getByTestId('song-section');
  assert.equal(await blocks.count(), 3);
  const widths = await blocks.evaluateAll((els) => els.map((el) => Math.round(el.getBoundingClientRect().width)));
  assert.ok(Math.abs(widths[0] - widths[2]) <= 2, 'equal bars, equal widths');

  // Drag the first block's edge right by about four bars' worth.
  const pxPerBar = (await blocks.first().boundingBox()).width / 8;
  const edge = await blocks.first().getByTestId('song-section-edge').boundingBox();
  await page.mouse.move(edge.x + edge.width / 2, edge.y + edge.height / 2);
  await page.mouse.down();
  await page.mouse.move(edge.x + edge.width / 2 + pxPerBar * 4, edge.y + edge.height / 2, { steps: 8 });
  await page.mouse.up();
  assert.equal((await sections())[0].bars, 12, 'dragging the edge four bars right makes it twelve');
  assert.match(await page.locator('.timeline-head .label').innerText(), /28 bars/i);

  // Drag the last block to the front.
  const last = await blocks.nth(2).boundingBox();
  const first = await blocks.first().boundingBox();
  await page.mouse.move(last.x + 20, last.y + last.height / 2);
  await page.mouse.down();
  await page.mouse.move(first.x + 5, first.y + first.height / 2, { steps: 10 });
  await page.mouse.up();
  assert.deepEqual((await sections()).map((s) => s.sceneName), ['Full', 'Pad', 'Keys'], 'a block dragged to the front moves there');

  // Click a block: its own editor.
  await blocks.nth(1).click();
  const editor = page.getByTestId('song-section-editor');
  await editor.waitFor();
  await editor.getByTestId('song-section-bars').press('ArrowUp');
  assert.equal((await sections())[1].bars, 13, 'the section editor steps its bars');
  await editor.getByLabel('Section name').fill('Verse');
  await editor.getByLabel('Section name').press('Tab');
  assert.equal((await sections())[1].name, 'Verse');
  await editor.getByLabel('Lyrics and chords').fill('Am    F\nHold on');
  await editor.getByLabel('Lyrics and chords').press('Tab');
  assert.equal((await sections())[1].chart, 'Am    F\nHold on');
  if (process.env.SONGS_SCREENSHOT) await page.screenshot({ path: process.env.SONGS_SCREENSHOT });

  // Play from the top: it becomes the current song and its sections run.
  await page.getByTestId('song-transport').getByTestId('transport-play').click();
  let p = await perf();
  assert.equal(p.setlist.currentIndex, 0);
  assert.equal(p.arrangement.playing, true);
  assert.equal(p.arrangement.songId, songId, 'what plays is this song\'s sections');
  assert.equal(await blocks.first().evaluate((el) => el.classList.contains('now')), true);
  assert.equal(await page.getByTestId('song-add-section').count(), 0, 'a song playing its sections is not edited mid-way');
  await page.getByTestId('song-transport').getByTestId('transport-stop').click();
  assert.equal((await perf()).arrangement.playing, false);

  // Songs move with Alt+arrows, and by their grip.
  await page.getByTestId('song-row').first().focus();
  await page.keyboard.press('Alt+ArrowDown');
  p = await perf();
  assert.equal(p.setlist.items[1].itemId, songId, 'Alt+Down moves the song down');
  assert.equal(p.setlist.currentIndex, 1, 'and it stays the current song');
  const grip = await page.getByTestId('song-row').nth(1).locator('.grip').boundingBox();
  const top = await page.getByTestId('song-row').first().boundingBox();
  await page.mouse.move(grip.x + 4, grip.y + 4);
  await page.mouse.down();
  await page.mouse.move(grip.x + 4, top.y + 2, { steps: 8 });
  await page.mouse.up();
  assert.equal((await perf()).setlist.items[0].itemId, songId, 'dragging the grip up moves it back to the top');

  // Remove a section.
  await page.getByTestId('song-row').first().click();
  await blocks.first().click();
  await page.getByTestId('song-section-remove').click();
  assert.equal((await sections()).length, 2);

  for (const width of [1280, 900, 700]) {
    await page.setViewportSize({ width, height: 1000 });
    assert.equal(await songsPage.evaluate((el) => el.scrollWidth > el.clientWidth + 1), false, `the page fits ${width} px`);
  }
  assert.deepEqual(errors, [], 'no uncaught page errors');
  console.log('songsPage: songs, sections drawn to scale, edge and block drags, the section editor, play from the top and moving songs work');
} finally {
  await browser.close();
  await server.close();
}
