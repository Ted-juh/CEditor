/**
 * The Device Profile Designer, driven in Chromium. Run with the rest: `npm run test:browser`.
 *
 *   - a profile generated from its maker's document (arturia-microfreak) opens as the DPD model
 *     converted from it when its source arrives (the page hands it over as the engine would): its
 *     label in the title, its parameters on the Parameters screen, the CC each is sent on
 *   - a 14-bit pair and an NRPN profile open the same way (moog-sub-37, sequential-prophet-6), every
 *     parameter counted as addressed: an NRPN wire is an address as much as a CC
 *   - the Parameters screen draws only the rows in view (a FANTOM's 7,710), scrolls to the last, and
 *     finds parameters by search; a row standing for a scope's instances says how many (JD-Xi ×37)
 *   - the Device structure screen shows how the device is talked to: its device id, identity, its
 *     parameters' blocks, the requests (a Roland RQ1 filled to its bytes, checksum and all) and what
 *     is asked when it connects; and edits them: a new device id reaches the requests' bytes, a value
 *     the schema refuses is put back, and a block's count reaches the totals
 *   - the drawer edits the selected parameter: its name, its controller, its range, and the table
 *     follows (arturia-microfreak's Spice)
 *   - the drawer lists a repeated block's instances (the JD-Xi's 37 drum keys) and gives one a name
 *     of its own, and takes it back
 *   - a hand-made DPD profile (roland-gaia-dpd) still opens from the bundled library
 *   - a profile with no model opens empty and says so, without an error
 *   - From the manual (utils/manualImport.js): a PDF manual opened through the file input is drawn,
 *     each row read from it lit on the page where it was found; a row picked in the list is the one
 *     lit; a name corrected and a row unticked reach the profile started from them, and a manual
 *     added to a profile already open adds the names it does not have
 *   - From the manual, pictures (utils/manualScan.js, utils/manualOcr.js): a scanned PDF's page read
 *     when asked, by the recogniser the editor carries and nothing fetched from anywhere else, shown
 *     straightened with its rows lit on it; photographs of two pages opened together, read as two
 *     pages in their names' order, the curled one (a photograph of a book) flattened
 *   - From the manual, message format (utils/manualFormat.js): a manual that explains its SysEx
 *     messages gives their shapes, each lit on its lines when picked, and added to the profile they
 *     show on Message shapes as from the manual and unconfirmed, until Capture asks the synth with
 *     one and its answer fits them
 *   - From the manual, dumps (utils/manualDump.js): a table of a dump's bytes read as parameters at
 *     their place, the packing proved by the manual's own count, and the dump added with its layout
 */
import { chromium } from 'playwright-core';
import { chromiumLaunchOptions } from './chromiumLaunch.mjs';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { imagePdf, textPdf } from '../test/support/pdfFixture.js';
import { drawChart, pngOf, spoil } from '../test/support/scanFixture.js';
import { dumpSources, hexOf } from '../src/CE_Application/utils/captureDumpSource.js';
import { legacyToDpd } from '../src/CE_Application/generated/dpd/from-legacy-core.mjs';
import { resolveModel } from '../src/CE_Application/generated/dpd/resolve.mjs';
import { checksumOf } from '../src/CE_Application/generated/dpd/codecs.mjs';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '../dist-scenery');
// The engine profiles, served where the page asks for them (./profiles/<id>.ceditor-device.json).
const PROFILES = join(dirname(fileURLToPath(import.meta.url)), '../../profiles/test');
const dpdLibrary = JSON.parse(await readFile(new URL('../src/CE_Application/generated/dpd/dpdLibrary.json', import.meta.url), 'utf8'));
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json' };

const server = createServer(async (req, res) => {
  try {
    const path = decodeURIComponent(req.url.split('?')[0]);
    const body = await readFile(path.startsWith('/profiles/') ? join(PROFILES, path.slice('/profiles/'.length)) : join(ROOT, path));
    res.writeHead(200, { 'content-type': TYPES[extname(req.url.split('?')[0])] ?? 'application/octet-stream' });
    res.end(body);
  } catch { res.writeHead(404); res.end('not found'); }
});
await new Promise((resolve) => server.listen(0, resolve));

const browser = await chromium.launch({ ...chromiumLaunchOptions(), args: ['--no-sandbox'] });
const failures = [];
const base = `http://127.0.0.1:${server.address().port}/profileDesigner.html`;

async function open(profile, extra = '') {
  const page = await browser.newPage({ viewport: { width: 1400, height: 800 } });
  const errors = [];
  const requested = [];
  page.on('pageerror', (error) => errors.push(String(error)));
  page.on('console', (m) => { if (m.type() === 'error' && !/favicon|404 \(Not Found\)/i.test(m.text())) errors.push(m.text()); });
  page.on('request', (r) => requested.push(r.url()));
  await page.goto(`${base}?profile=${encodeURIComponent(profile)}${extra}`);
  await page.waitForFunction(() => window.__designerMounted === true);
  return { page, errors, requested };
}

async function check(name, fn) {
  try { await fn(); console.log(`  ok  ${name}`); } catch (e) { failures.push(`${name}: ${e.message}`); console.log(`  FAIL ${name}\n       ${e.message}`); }
}

for (const [profile, label, param, wire] of [
  ['arturia-microfreak', 'Arturia MicroFreak', 'Spice', 'CC 2'],
  ['moog-sub-37', null, null, null],
  ['sequential-prophet-6', null, null, null],
  ['waldorf-blofeld', 'Waldorf Blofeld', null, null],
  ['roland-jd-xi', null, null, null],
]) {
  await check(`${profile}: opens its converted DPD model`, async () => {
    const { page, errors } = await open(profile);
    await page.waitForFunction(() => !/No profile/.test(document.querySelector('.crumb')?.textContent ?? 'No profile'), null, { timeout: 15000 });
    const crumb = await page.textContent('.crumb');
    if (label) assert.match(crumb, new RegExp(label), 'its label in the title');
    // Only the rows in view are drawn: search for the parameter, as a person would.
    if (param) { await page.fill('.screen.active .psearch', param); await page.waitForTimeout(100); }
    const text = await page.textContent('.dpd-app');
    if (param) assert.match(text, new RegExp(param), `${param} on the Parameters screen`);
    if (wire) assert.match(text.replace(/\s+/g, ' '), new RegExp(wire.replace(' ', '\\s*')), `${param} sent on ${wire}`);
    // Every parameter has a write wire the Designer counts (CC, CC pair, NRPN): none "needs a write address".
    const [, clean, all] = /(\d+) of (\d+)\s*round-trip cleanly/.exec(text.replace(/\s+/g, ' ')) ?? [];
    assert.ok(all && clean === all, `${clean} of ${all} round-trip cleanly`);
    assert.deepEqual(errors, []);
    await page.close();
  });
}

// Profiles that read a dump back: the Bulk dumps screen shows their layouts, without an error, even a
// KRONOS's (1,662 fields of 2,862 parameters, bit fields carried for the engine) and a Yamaha's
// collection. Its rows once each held a <select> of every parameter, which hung the designer; and a
// KRONOS drum kit's dump (20,352 fields, 43,921 bytes) is drawn a part at a time.
for (const [profile, dumps] of [['waldorf-blofeld', 1], ['korg-kronos', 1], ['yamaha-reface-dx', 2], ['korg-kronos-drum-kit', 1]]) {
  await check(`${profile}: its dumps on the Bulk dumps screen`, async () => {
    const { page, errors } = await open(profile);
    await page.waitForFunction(() => !/No profile/.test(document.querySelector('.crumb')?.textContent ?? 'No profile'), null, { timeout: 20000 });
    const summary = await page.textContent('.dpd-app');
    const [, count] = /(\d+)\s*dumps?/.exec(summary.replace(/\s+/g, ' ')) ?? [];
    assert.ok(Number(count) >= dumps, `${count} dumps listed`);
    // On the Bulk dumps screen itself: the first dump's layout, a row a field.
    await page.locator('.tnode', { hasText: 'Bulk dumps' }).click();
    await page.waitForSelector('.screen.active .dlrow', { timeout: 30000 });
    assert.ok(await page.locator('.screen.active .dlrow').count() >= 1, 'its layout rows');
    assert.deepEqual(errors, []);
    await page.close();
  });
}

const shown = (page, timeout) => page.waitForFunction(() => !/No profile/.test(document.querySelector('.crumb')?.textContent ?? 'No profile'), null, { timeout });

await check('roland-fantom: 7,710 parameters, only the rows in view drawn, and the last reached by scrolling', async () => {
  const { page, errors } = await open('roland-fantom');
  await shown(page, 30000);
  await page.waitForSelector('.screen.active tr.prow');
  const total = Number(/Search (\d+) parameters/.exec(await page.getAttribute('.screen.active .psearch', 'placeholder'))?.[1]);
  assert.ok(total > 7000, `${total} parameters`);
  const drawn = await page.locator('.screen.active tr.prow').count();
  assert.ok(drawn > 5 && drawn < 120, `${drawn} rows drawn of ${total}`);
  // Every row one height, so the scroller is as tall as all of them.
  const { scrollHeight, rowHeight } = await page.$eval('.screen.active .vlist', (el) => ({ scrollHeight: el.scrollHeight, rowHeight: el.querySelector('tr.prow').getBoundingClientRect().height }));
  assert.ok(Math.abs(scrollHeight - total * rowHeight) < rowHeight * 4, `scroller ${scrollHeight}px for ${total} rows of ${rowHeight}px`);
  await page.$eval('.screen.active .vlist', (el) => { el.scrollTop = el.scrollHeight; });
  await page.waitForFunction(() => !document.querySelector('.screen.active tr.prow:last-of-type ~ tr.vspace'));
  const after = await page.$eval('.screen.active .vlist tbody', (tb) => {
    const rows = [...tb.querySelectorAll('tr.prow')];
    return { drawn: rows.length, nextIsAddRow: rows.at(-1)?.nextElementSibling?.classList.contains('emptyrow') };
  });
  assert.ok(after.drawn < 120 && after.nextIsAddRow, `at the end: ${JSON.stringify(after)}`);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('roland-jd-xi: search finds a drum key\'s parameters, a row standing for its 37 keys', async () => {
  const { page, errors } = await open('roland-jd-xi');
  await shown(page, 20000);
  await page.fill('.screen.active .psearch', 'drums partial name');
  await page.waitForFunction(() => /\d+ of \d+/.test(document.querySelector('.screen.active .pcount')?.textContent ?? ''));
  const [, found, all] = /(\d+) of (\d+)/.exec(await page.textContent('.screen.active .pcount'));
  assert.ok(Number(found) >= 1 && Number(found) < Number(all), `${found} of ${all}`);
  const tags = await page.locator('.screen.active tr.prow .inst').allTextContents();
  assert.ok(tags.includes('×37'), `instance tags: ${tags.join(', ')}`);
  await page.fill('.screen.active .psearch', 'no parameter is called this');
  await page.waitForSelector('.screen.active tr.vnone');
  assert.deepEqual(errors, []);
  await page.close();
});

await check('roland-jd-xi: the drawer lists a drum key parameter\'s 37 keys, and one key gets a name of its own', async () => {
  const { page, errors } = await open('roland-jd-xi');
  await shown(page, 20000);
  await page.fill('.screen.active .psearch', 'drums partial name');
  await page.locator('.screen.active tr.prow', { has: page.locator('.inst', { hasText: '×37' }) }).first().click();
  await page.waitForSelector('.screen.active .ilist .irow[data-instance="72"]');
  assert.equal(await page.locator('.screen.active .ilist .irow').count(), 37, 'keys 36 to 72');
  const key = (n) => page.locator(`.screen.active .ilist .irow[data-instance="${n}"]`);
  const was = await key(40).locator('.iname-in').inputValue();
  const commit = async (field, value) => {
    await field.fill(value);
    await field.evaluate((el) => el.dispatchEvent(new Event('change', { bubbles: true })));
  };
  await commit(key(40).locator('.iname-in'), 'Key 40 Own Name');
  await page.waitForSelector('.screen.active .ilist .irow.own[data-instance="40"]');
  assert.equal(await key(40).locator('.iname-in').inputValue(), 'Key 40 Own Name');
  assert.equal(await page.locator('.screen.active .ilist .irow.own').count(), 1, 'only key 40 has a name of its own');
  // Emptied, it is the block's again.
  await commit(key(40).locator('.iname-in'), '');
  await page.waitForFunction(() => !document.querySelector('.screen.active .ilist .irow.own'));
  assert.equal(await key(40).locator('.iname-in').inputValue(), was);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('roland-jd-xi: the Device structure screen shows its requests, its blocks and what it asks on connecting', async () => {
  const { page, errors } = await open('roland-jd-xi');
  await shown(page, 20000);
  await page.locator('.tnode', { hasText: 'Device structure' }).click();
  await page.waitForSelector('.screen.active tr.dsreq');
  const text = (await page.textContent('.screen.active')).replace(/\s+/g, ' ');
  // Request Setup: the RQ1 shape at 01 00 00 00, 3B bytes, answered by the setup dump; its bytes, with
  // Roland's checksum (44) computed from the shape, in the tooltip.
  const setup = page.locator('.screen.active tr.dsreq', { hasText: 'Request Setup' });
  assert.match((await setup.textContent()).replace(/\s+/g, ' '), /rq1 01 00 00 00 · 00 00 00 3B\s*dump · Setup/);
  assert.equal(await setup.locator('.rqmsg').getAttribute('title'), 'F0 41 10 00 00 00 0E 11 01 00 00 00 00 00 00 3B 44 F7');
  const keys = page.locator('.screen.active tr.dsscope', { hasText: 'Drums · Key' });
  assert.match(await keys.textContent(), /Drums · Key\s*145/, 'the drum keys, 145 parameters');
  assert.equal(await keys.locator('.ds-inst').inputValue(), '37', 'as one block of 37');
  assert.match(text, /When it connects · Reads the device into the panel/);
  const identity = await Promise.all(['manufacturerId', 'family', 'member'].map((k) => page.inputValue(`.screen.active .ds-id-${k}`)));
  assert.deepEqual(identity, ['41', '0E 03', '00 00'], 'its identity');
  assert.equal(await page.inputValue('.screen.active .ds-devid'), '10', 'its device id');

  // Edited: the device id reaches the request's bytes; a value the schema refuses puts the field back;
  // the drum keys' count reaches the totals.
  const commit = async (sel, value) => {
    const field = page.locator(sel);
    await field.fill(value);
    await field.evaluate((el) => el.dispatchEvent(new Event('change', { bubbles: true })));
  };
  await commit('.screen.active .ds-devid', '11');
  await page.waitForFunction(() => [...document.querySelectorAll('.screen.active tr.dsreq')]
    .find((r) => r.textContent.includes('Request Setup'))?.querySelector('.rqmsg')?.title.startsWith('F0 41 11 '));
  assert.equal(await setup.locator('.rqmsg').getAttribute('title'), 'F0 41 11 00 00 00 0E 11 01 00 00 00 00 00 00 3B 44 F7');
  await commit('.screen.active .ds-devid', 'ZZ');
  assert.equal(await page.inputValue('.screen.active .ds-devid'), '11', 'a refused value is put back');
  const onDevice = async () => Number((await page.textContent('.screen.active .dshead .lm')).match(/(\d+) on the device/)[1]);
  const before = await onDevice();
  await commit('.screen.active tr.dsscope:has-text("Drums · Key") .ds-inst', '36');
  await page.waitForFunction((n) => document.querySelector('.screen.active .dshead .lm')?.textContent.includes(`${n} on the device`), before - 145);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('arturia-microfreak: the drawer edits a parameter, and the table follows', async () => {
  const { page, errors } = await open('arturia-microfreak');
  await shown(page, 20000);
  await page.fill('.screen.active .psearch', 'Spice');
  await page.locator('.screen.active tr.prow', { hasText: 'Spice' }).first().click();
  const commit = async (selector, value) => {
    const field = page.locator(`.screen.active .pfields ${selector}`);
    await field.fill(value);
    await field.evaluate((el) => el.dispatchEvent(new Event('change', { bubbles: true })));
  };
  await commit('.pf-name', 'Spice Edited');
  await page.fill('.screen.active .psearch', 'Spice Edited');
  const row = page.locator('.screen.active tr.prow', { hasText: 'Spice Edited' });
  await row.waitFor();
  // The row's cells, each on its own: its text run together reads "CC 99" and "0 – 127" as "CC 990".
  const cellsShow = (re) => page.waitForFunction((src) => [...(document.querySelector('.screen.active tr.prow')?.querySelectorAll('td') ?? [])]
    .some((td) => new RegExp(src).test(td.textContent.replace(/\s+/g, ' ').trim())), re.source);
  await commit('.pf-cc', '99');
  await cellsShow(/^CC 99$/);
  await commit('.pf-max', '100');
  await cellsShow(/^0 – 100$/);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('roland-gaia-dpd: a hand-made DPD profile opens from the bundled library', async () => {
  const { page, errors } = await open('roland-gaia-dpd');
  await page.waitForFunction(() => !/No profile/.test(document.querySelector('.crumb')?.textContent ?? 'No profile'), null, { timeout: 15000 });
  assert.match(await page.textContent('.crumb'), /GAIA/);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('a profile with no model opens empty, without an error', async () => {
  const { page, errors } = await open('no-such-profile');
  await page.waitForTimeout(500);
  assert.deepEqual(errors, []);
  await page.close();
});

// A manual as a word processor writes one: a control change chart, a heading over each group, a
// row's options on lines of their own, the chart carrying on over a page break.
const MANUAL = Buffer.from(textPdf([[
  { x: 50, y: 40, text: 'Control Change List', size: 16 },
  { x: 50, y: 70, text: 'CC#' }, { x: 90, y: 70, text: 'Parameter' }, { x: 300, y: 70, text: 'Range' }, { x: 360, y: 70, text: 'Values' },
  { x: 50, y: 92, text: 'OSCILLATOR', size: 12 },
  { x: 50, y: 108, text: '9' }, { x: 90, y: 108, text: 'Osc Tpye' }, { x: 300, y: 108, text: '0-2' }, { x: 360, y: 108, text: '0: Saw' },
  { x: 360, y: 121, text: '1: Square' }, { x: 360, y: 134, text: '2: Triangle' },
  { x: 50, y: 147, text: '14' }, { x: 90, y: 147, text: 'Osc Shape' }, { x: 300, y: 147, text: '0-127' },
  { x: 50, y: 166, text: 'FILTER', size: 12 },
  { x: 50, y: 182, text: '74' }, { x: 90, y: 182, text: 'Cutoff' }, { x: 300, y: 182, text: '0-127' },
  { x: 50, y: 195, text: '71' }, { x: 90, y: 195, text: 'Resonance' }, { x: 300, y: 195, text: '0-127' },
], [
  { x: 50, y: 50, text: '77' }, { x: 90, y: 50, text: 'Spice' }, { x: 300, y: 50, text: '0-127' },
  { x: 50, y: 63, text: '20' }, { x: 90, y: 63, text: 'Env Amount' }, { x: 300, y: 63, text: '0-127' },
]], { title: 'Test Synth MIDI Implementation' }));

async function openManual(page) {
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  await page.setInputFiles('.screen.active .mi-open input[type=file]', { name: 'test-synth.pdf', mimeType: 'application/pdf', buffer: MANUAL });
  // Drawn, and its rows lit on it.
  await page.waitForSelector('.screen.active .mi-hl', { timeout: 30000 });
}

await check('From the manual: a PDF drawn with its rows lit where they were read, one picked, corrected, and a profile started from them', async () => {
  const { page, errors } = await open('no-such-profile');
  await openManual(page);
  const text = (await page.textContent('.screen.active')).replace(/\s+/g, ' ');
  assert.match(text, /6 rows read/);
  assert.match(text, /test-synth\.pdf · 2 pages/);
  // Page 1: four rows, each a box on the drawn page, in the order they run down it.
  assert.equal(await page.locator('.screen.active .mi-hl').count(), 4, 'a box a row on page 1');
  const canvas = await page.locator('.screen.active .mi-sheet canvas').boundingBox();
  assert.ok(canvas.width > 300 && canvas.height > 400, `the page drawn ${canvas.width}x${canvas.height}`);
  const boxes = await page.locator('.screen.active .mi-hl').evaluateAll((els) => els.map((el) => el.getBoundingClientRect()).map((r) => ({ top: r.top, left: r.left, width: r.width })));
  assert.ok(boxes.every((b, i) => i === 0 || b.top > boxes[i - 1].top), 'the boxes run down the page');
  assert.ok(boxes.every((b) => b.left >= canvas.x - 4 && b.left < canvas.x + canvas.width * 0.2), 'each box starts at its row');
  // Was the page drawn at all? Text is dark pixels in the box of its row.
  const inked = await page.evaluate(() => {
    const c = document.querySelector('.screen.active .mi-sheet canvas');
    const ctx = c.getContext('2d');
    const data = ctx.getImageData(0, 0, c.width, c.height).data;
    let dark = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i] < 128) dark += 1;
    return dark;
  });
  assert.ok(inked > 500, `${inked} dark pixels: the text is drawn`);

  // Picking "Cutoff" in the list lights its box, and the box sits on its line of the page.
  await page.locator('.screen.active .mi-row', { hasText: 'Cutoff' }).click();
  const sel = await page.locator('.screen.active .mi-hl.sel').boundingBox();
  assert.ok(Math.abs(sel.y - boxes[2].top) < 3, 'the box lit is the third row\'s');
  assert.match(await page.locator('.screen.active .mi-raw').textContent(), /74\s+Cutoff\s+0-127/);
  // And the other way: the box for the first row picks it in the list.
  await page.locator('.screen.active .mi-hl').first().click();
  assert.match(await page.locator('.screen.active .mi-row.sel').textContent(), /Osc Tpye/);
  assert.match(await page.locator('.screen.active .mi-row.sel').textContent(), /3 options/);
  // The misprint corrected, and Osc Shape left out.
  await page.fill('#mi-edit-name', 'Osc Type');
  await page.locator('.screen.active .mi-row', { hasText: 'Osc Shape' }).locator('input[type=checkbox]').uncheck();
  // The chart's second page: its rows, the break flagged.
  await page.locator('.screen.active .mi-nav[aria-label="Next page"]').click();
  await page.waitForFunction(() => document.querySelectorAll('.screen.active .mi-hl').length === 2);
  await page.locator('.screen.active .mi-row', { hasText: 'Spice' }).click();
  assert.match(await page.locator('.screen.active .mi-notes').textContent(), /Continues the table from page 1/);

  await page.fill('.screen.active .mi-label input', 'Test Synth');
  await page.locator('.screen.active button', { hasText: 'Start the profile from 5 parameters' }).click();
  await page.waitForFunction(() => /Test Synth/.test(document.querySelector('.crumb')?.textContent ?? ''));
  assert.match(await page.textContent('.profilecard'), /5 params/);
  assert.match(await page.textContent('.screen.active'), /Came through:.*5 parameter names/s);
  await page.locator('.tnode', { hasText: 'Parameters' }).click();
  const params = (await page.textContent('.screen.active')).replace(/\s+/g, ' ');
  for (const name of ['Osc Type', 'Cutoff', 'Resonance', 'Spice', 'Env Amount']) assert.match(params, new RegExp(name), `${name} in the profile`);
  assert.doesNotMatch(params, /Osc Tpye|Osc Shape/);
  if (process.env.CE_MANUAL_SHOT) {
    await page.locator('.tnode', { hasText: 'From the manual' }).click();
    await page.locator('.screen.active .mi-row', { hasText: 'Spice' }).click();
    await page.locator('.screen.active .mi-nav[aria-label="Previous page"]').click();
    await page.locator('.screen.active .mi-row', { hasText: 'Osc Type' }).click();
    await page.waitForTimeout(300);
    await page.screenshot({ path: process.env.CE_MANUAL_SHOT });
  }
  assert.deepEqual(errors, []);
  await page.close();
});

await check('From the manual, then the synth: each name checked on the hardware, the synth believed where the chart differs', async () => {
  const { page, errors } = await open('no-such-profile');
  await openManual(page);
  await page.fill('.screen.active .mi-label input', 'Test Synth');
  await page.locator('.screen.active button', { hasText: 'Start the profile from 6 parameters' }).click();
  await page.waitForFunction(() => /Test Synth/.test(document.querySelector('.crumb')?.textContent ?? ''));
  await page.locator('.screen.active .mi-verify').click();
  const card = page.locator('.screen.active .card.verify');
  await card.waitFor();
  const sweep = async (cc, top = 127, step = 9) => {
    for (let v = 0; v <= top; v += step) await page.evaluate(([c, x]) => window.__synthSends(`B0 ${c.toString(16)} ${x.toString(16)}`), [cc, v]);
    await page.evaluate(([c, x]) => window.__synthSends(`B0 ${c.toString(16)} ${x.toString(16)}`), [cc, top]);
  };
  const said = async () => (await card.textContent()).replace(/\s+/g, ' ');
  assert.match(await said(), /0 of 6 confirmed/);
  assert.match(await said(), /Move OSCILLATOR · Osc Tpye on the synth.*The manual says CC 9/);
  // A message from before Listen is not one that moved since.
  await page.evaluate(() => window.__synthSends('B0 09 02'));
  await card.locator('button', { hasText: 'Listen' }).click();
  await card.locator('.verdict[data-verdict="nothing"]', { hasText: 'Waiting for the synth' }).waitFor();
  // The three-way switch: three positions are a reading.
  for (const v of [0, 1, 2]) await page.evaluate((x) => window.__synthSends(`B0 09 0${x}`), v);
  await card.locator('.verdict[data-verdict="agrees"]').waitFor();
  assert.match(await said(), /The manual is right.*CC 9, from 0 to 2, as the manual says/);
  await card.locator('button', { hasText: 'keep CC 9' }).click();
  assert.match(await said(), /1 of 6 confirmed/);
  // Osc Shape: skipped. Cutoff: the synth sends 75 where the chart printed 74, and is believed.
  await card.locator('button', { hasText: 'Skip this one' }).click();
  assert.match(await said(), /Move FILTER · Cutoff/);
  await card.locator('button', { hasText: 'Listen' }).click();
  await sweep(75);
  await card.locator('.verdict[data-verdict="differs"]').waitFor();
  assert.match(await said(), /The synth disagrees with the manual.*sent CC 75.*the manual says CC 74/);
  await card.locator('button', { hasText: 'keep CC 75' }).click();
  // Resonance: two controllers moving together settle nothing, and nothing is offered to keep.
  await card.locator('button', { hasText: 'Listen' }).click();
  for (let v = 0; v <= 127; v += 16) {
    await page.evaluate((x) => { window.__synthSends(`B0 47 ${x.toString(16)}`); window.__synthSends(`B0 48 ${x.toString(16)}`); }, v);
  }
  await card.locator('.verdict[data-verdict="unclear"]').waitFor();
  assert.equal(await card.locator('button', { hasText: /keep CC/ }).count(), 0);
  assert.match(await said(), /2 of 6 confirmed/);
  // The synth has sent controllers, so a session below can learn the rest live, with no dump.
  await card.locator('button', { hasText: 'Stop listening' }).click();
  const screen = page.locator('.screen.active');
  assert.match(await screen.locator('.mode').textContent(), /Mode: live/);
  await screen.locator('button', { hasText: 'Start a session' }).click();
  await screen.locator('button', { hasText: 'Start capturing' }).click();
  await sweep(80);
  await screen.locator('.hypothesis:not(.verdict)', { hasText: /cc 80 moved/ }).waitFor();
  // Named, kept, and added to the profile as a parameter on the controller the synth sent.
  await screen.locator('button', { hasText: 'Name it' }).click();
  await screen.locator('input[placeholder^="Name"]').fill('Drive');
  await screen.locator('button', { hasText: 'Keep it' }).click();
  await screen.locator('.add-to-profile', { hasText: 'Add 1 to the profile' }).click();
  await screen.locator('.harvested li[data-outcome="added"]', { hasText: 'Drive' }).waitFor();
  await screen.locator('.learned .in-profile').waitFor();
  assert.equal(await screen.locator('.add-to-profile').textContent(), 'Nothing new to add');
  await page.locator('.tnode', { hasText: 'Parameters' }).click();
  const params = (await page.textContent('.screen.active')).replace(/\s+/g, ' ');
  assert.match(params, /Cutoff/);
  assert.match(params, /Drive.*CC 80|CC 80.*Drive/);
  if (process.env.CE_VERIFY_SHOT) {
    await page.locator('.tnode', { hasText: 'Capture' }).click();
    await page.waitForTimeout(200);
    await page.screenshot({ path: process.env.CE_VERIFY_SHOT });
  }
  assert.deepEqual(errors, []);
  await page.close();
});

await check('Capture asks the synth for the profile\'s dump and learns a control from the answers', async () => {
  // The GAIA's patch common dump, as the synth would frame it: header, data, Roland checksum, F7.
  const gaia = resolveModel(legacyToDpd(JSON.parse(await readFile(join(PROFILES, 'roland-gaia-sh01.ceditor-device.json'), 'utf8'))).model, dpdLibrary);
  const common = gaia.dumps.find((d) => d.id === 'common');
  const source = dumpSources(gaia).find((d) => d.id === 'common');
  const entry = common.layout.find((e) => e.offset >= 20 && !e.codec && !e.size);
  const data = Array.from({ length: common.message.payload.size }, (_, i) => (i * 7) % 100);
  const answer = () => {
    const body = [...source.prefix, ...data];
    const cs = common.message.checksum;
    return { [hexOf(source.request)]: [hexOf([...body, checksumOf(cs.type, body.slice(cs.fromOffset, cs.toOffset + 1)), 0xF7])] };
  };

  const { page, errors } = await open('roland-gaia-sh01', '&synth=1');
  await shown(page, 20000);
  await page.locator('.tnode', { hasText: 'Capture' }).click();
  const screen = page.locator('.screen.active');
  assert.match(await screen.locator('.mode').textContent(), /Mode: dump/);
  await screen.locator('.dump-choice select').selectOption('common');
  assert.match(await screen.textContent(), /asks the synth for its Patch Common dump each time/);
  await page.evaluate((book) => { window.__answerBook = book; }, answer());
  await screen.locator('button', { hasText: 'Start a session' }).click();
  assert.match(await screen.textContent(), /Comparing the Patch Common dump/);
  for (let i = 1; i <= 3; i += 1) {
    await screen.locator('button', { hasText: 'Take a baseline dump' }).click();
    await screen.locator('.pill', { hasText: `${i}/3` }).waitFor();
  }
  await screen.locator('button', { hasText: 'Start capturing' }).click();
  for (const [n, value] of [[1, 0], [2, 64], [3, 127]]) {
    data[entry.offset] = value;
    await page.evaluate((book) => { window.__answerBook = book; }, answer());
    await screen.locator('button', { hasText: 'Captured' }).click();
    await screen.locator('.note.inline', { hasText: `${n} observation` }).waitFor();
  }
  await screen.locator('.hypothesis', { hasText: new RegExp(`one byte at offset ${entry.offset}\\b`) }).waitFor();
  const sent = await page.evaluate(() => window.__sentToSynth);
  assert.equal(sent.length, 6, 'one request a dump, and nothing else');
  // The profile already maps that byte: named as the profile names it and confirmed, it confirms it.
  const holder = Object.values(gaia.scopes).flatMap((sc) => sc.parameters).find((p) => p.id === entry.param);
  await screen.locator('button', { hasText: 'Name it' }).click();
  await screen.locator('input[placeholder^="Name"]').fill(holder.name);
  await screen.locator('label.check input').check();
  await screen.locator('button', { hasText: 'Keep it' }).click();
  await screen.locator('.add-to-profile').click();
  await screen.locator('.harvested li[data-outcome="confirmed"]', { hasText: new RegExp(`offset ${entry.offset} of Patch Common is already ${holder.name}`) }).waitFor();
  assert.ok(sent.every((hex) => hex === 'F0 41 10 00 00 41 11 10 00 00 00 00 00 00 3D 33 F7'), sent.join(' | '));
  if (process.env.CE_DUMP_SHOT) await page.screenshot({ path: process.env.CE_DUMP_SHOT });
  assert.deepEqual(errors, []);
  await page.close();
});

await check('A manual\'s address map checked by a dump: the name offered at the byte that moved, the address agreeing, and undone', async () => {
  const gaia = resolveModel(legacyToDpd(JSON.parse(await readFile(join(PROFILES, 'roland-gaia-sh01.ceditor-device.json'), 'utf8'))).model, dpdLibrary);
  const common = gaia.dumps.find((d) => d.id === 'common');
  const source = dumpSources(gaia).find((d) => d.id === 'common');
  const data = Array.from({ length: common.message.payload.size }, (_, i) => (i * 7) % 100);
  const answer = () => {
    const body = [...source.prefix, ...data];
    const cs = common.message.checksum;
    return { [hexOf(source.request)]: [hexOf([...body, checksumOf(cs.type, body.slice(cs.fromOffset, cs.toOffset + 1)), 0xF7])] };
  };
  const { page, errors } = await open('roland-gaia-sh01', '&synth=1');
  await shown(page, 20000);
  // Two rows of an address map, at bytes the GAIA's own profile leaves unmapped (46 and 47).
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  const map = [
    'Patch Common',
    '+------+-----------+------------------------------------+',
    '| 00 2E | 0aaa aaaa | Secret Level             (0 - 127) |',
    '| 00 2F | 0aaa aaaa | Secret Depth             (0 - 127) |',
    '+------+-----------+------------------------------------+',
  ].join('\n');
  await page.setInputFiles('.screen.active .mi-open input[type=file]', { name: 'map.txt', mimeType: 'text/plain', buffer: Buffer.from(map) });
  await page.locator('.screen.active button', { hasText: 'Add 2 to this profile' }).click();

  await page.locator('.tnode', { hasText: 'Capture' }).click();
  const screen = page.locator('.screen.active');
  await screen.locator('.dump-choice select').selectOption('common');
  await page.evaluate((book) => { window.__answerBook = book; }, answer());
  await screen.locator('button', { hasText: 'Start a session' }).click();
  for (let i = 1; i <= 3; i += 1) {
    await screen.locator('button', { hasText: 'Take a baseline dump' }).click();
    await screen.locator('.pill', { hasText: `${i}/3` }).waitFor();
  }
  await screen.locator('button', { hasText: 'Start capturing' }).click();
  for (const [n, value] of [[1, 0], [2, 64], [3, 127]]) {
    data[46] = value;
    await page.evaluate((book) => { window.__answerBook = book; }, answer());
    await screen.locator('button', { hasText: 'Captured' }).click();
    await screen.locator('.note.inline', { hasText: `${n} observation` }).waitFor();
  }
  await screen.locator('.hypothesis', { hasText: /one byte at offset 46\b/ }).waitFor();
  await screen.locator('button', { hasText: 'Name it' }).click();
  // The manual's name for the byte that moved, offered; Secret Depth is at 47, and is not.
  const offered = screen.locator('.from-manual');
  assert.match((await offered.textContent()).replace(/\s+/g, ' '), /puts this at 00 2E, offset 46 of the dump/);
  assert.equal(await offered.locator('button').count(), 1);
  await offered.locator('button', { hasText: 'Secret Level' }).click();
  assert.equal(await screen.locator('input[placeholder^="Name"]').inputValue(), 'Secret Level');
  await screen.locator('label.check input').check();
  await screen.locator('button', { hasText: 'Keep it' }).click();
  await screen.locator('.add-to-profile', { hasText: 'Add 1 to the profile' }).click();
  await screen.locator('.harvested li[data-outcome="extended"] [data-address="agrees"]').waitFor();
  await screen.locator('.learned .in-profile').waitFor();
  // Undo takes the field back out of the dump, and it can be added again.
  await page.evaluate(() => window.__undo());
  await screen.locator('.add-to-profile', { hasText: 'Add 1 to the profile' }).waitFor();
  assert.equal(await screen.locator('.learned .in-profile').count(), 0);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('From the manual: a plain-text transcription, its rows lit on its lines', async () => {
  const { page, errors } = await open('no-such-profile');
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  const text = 'CONTROL CHANGE\n74\tCutoff\t0-127\n71\tResonance\t0-127\n\nSome prose that is not a row.\n';
  await page.setInputFiles('.screen.active .mi-open input[type=file]', { name: 'chart.txt', mimeType: 'text/plain', buffer: Buffer.from(text) });
  await page.waitForSelector('.screen.active .mi-tline.hit');
  assert.equal(await page.locator('.screen.active .mi-tline.hit').count(), 2);
  await page.locator('.screen.active .mi-row', { hasText: 'Resonance' }).click();
  assert.match(await page.locator('.screen.active .mi-tline.sel').textContent(), /3\s*71\s+Resonance/);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('From the manual, message format: the shapes a manual explains, lit on their lines, added unconfirmed, and confirmed by the synth', async () => {
  const { page, errors } = await open('arturia-microfreak', '&synth=1');
  await shown(page, 15000);
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  const text = [
    'MIDI IMPLEMENTATION',
    '1. Data Set 1 DT1 (12H)',
    'F0H 41H 0nH 14H 12H aaH bbH ccH ddH ... eeH sum F7H',
    'The model ID of the D-50 is 14H.',
    '2. Request Data 1 RQ1 (11H)',
    'F0H 41H 0nH 14H 11H aaH bbH ccH ssH ttH uuH sum F7H',
    'Example: F0 41 00 14 12 00 00 00 18 68 F7',
  ].join('\n');
  await page.setInputFiles('.screen.active .mi-open input[type=file]', { name: 'd50.txt', mimeType: 'text/plain', buffer: Buffer.from(text) });
  // No parameter rows on it, so the screen opens on what it does have.
  await page.waitForSelector('.screen.active .mi-shape');
  assert.match(await page.textContent('.screen.active .mi-view-format'), /Message format\s*2/);
  const ids = await page.locator('.screen.active .mi-fmt-ids').textContent();
  assert.match(ids, /Roland/);
  assert.match(ids, /Model ID\s*14/);
  // Step 3: the checksum as a decision, proved by the example printed on the page.
  const sum = page.locator('.screen.active .mi-dec-checksum');
  assert.match(await sum.textContent(), /✓ proved/);
  assert.match(await sum.textContent(), /Gives 68, the checksum printed in the dt1 example/);
  // Chosen against the example: contradicted, and the nearest that fits offered.
  await sum.locator('select[aria-label=Checksum]').selectOption('xor|address');
  assert.match(await sum.textContent(), /✗ the manual disagrees with itself/);
  assert.match(await sum.textContent(), /Gives 18; the dt1 example prints 68/);
  await sum.locator('.mi-dec-use').click();
  assert.match(await sum.textContent(), /✓ proved/);
  // Its example, lit on the page.
  await sum.locator('.mi-said', { hasText: 'Example: F0 41 00 14 12' }).click();
  assert.match(await page.locator('.screen.active .mi-tline.fmt').textContent(), /7\s*Example: F0 41 00 14 12/);
  await page.locator('.screen.active .mi-shape', { hasText: 'rq1' }).click();
  assert.match(await page.locator('.screen.active .mi-tline.fmt').textContent(), /6\s*F0H 41H 0nH 14H 11H/);
  await page.locator('.screen.active .mi-add-format').click();
  assert.match(await page.textContent('.screen.active'), /Added 2 message shapes.*to this profile, marked unconfirmed/);
  await page.locator('.tnode', { hasText: 'Message shapes' }).click();
  const shapes = page.locator('.screen.active .layoutbox');
  assert.match(await shapes.filter({ hasText: 'DT1' }).textContent(), /from the manual, p\.1 · unconfirmed/);
  assert.match(await shapes.filter({ hasText: 'RQ1' }).textContent(), /F0 41/);

  // Step 2: the synth answers an RQ1 built from the format with the manual's own example, and that
  // confirms both shapes. Whatever device ID it is asked with, it answers as device 10.
  await page.evaluate(() => {
    for (const dev of ['7F', '10', '00']) window.__answerBook[`F0 41 ${dev} 14 11 00 00 00 00 00 01 7F F7`] = ['F0 41 10 14 12 00 00 00 18 68 F7'];
  });
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  await page.locator('.screen.active .mi-verify').click();
  const card = page.locator('.screen.active .format-check');
  await card.waitFor();
  assert.match(await card.textContent(), /2 from the manual, unconfirmed/);
  await card.locator('input[aria-label=Address]').fill('00 00 00');
  await card.locator('input[aria-label=Address]').dispatchEvent('change');
  await card.locator('.fmt-ask').click();
  await card.locator('.fmt-msg.fits').waitFor({ timeout: 10000 });
  assert.match(await card.locator('.fmt-msg').first().textContent(), /✓ dt1.*Answer to rq1.*Fits, checksum right\..*Device byte 10/s);
  await card.locator('.fmt-keep', { hasText: 'Mark dt1, rq1 confirmed' }).click();
  assert.match(await card.textContent(), /Marked 2 message shapes confirmed on the synth/);
  await page.locator('.tnode', { hasText: 'Message shapes' }).click();
  assert.doesNotMatch(await page.locator('.screen.active').textContent(), /unconfirmed/);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('From the manual, dumps by address: each block of the address map framed at its start, asked for by the RQ1, and added', async () => {
  const { page, errors } = await open('arturia-microfreak');
  await shown(page, 15000);
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  const text = [
    'Parameter Address Map',
    '| Start Address | Description          |',
    '| 20 00 00 00   | Temporary Tone       |',
    '* Temporary Tone',
    '| Offset Address |                     |',
    '|   00 00 00    | Tone Common         |',
    '|   00 01 00    | Tone Filter         |',
    '* Tone Common',
    '|   00 00 | 0aaa aaaa | Tone Level   (0 - 127) |',
    '|   00 01 | 0aaa aaaa | Tone Pan   (0 - 127)   |',
    '| 00 00 00 03 | Total Size                  |',
    '* Tone Filter',
    '|   00 00 | 0aaa aaaa | Cutoff   (0 - 127)    |',
    '|   00 01 | 0aaa aaaa | Resonance   (0 - 127) |',
    '| 00 00 00 02 | Total Size                  |',
    'Data Request 1 RQ1 11H',
    'F0H 41H dev 00H 00H 5BH 11H aaH bbH ccH ddH ssH ttH uuH vvH sum F7H',
    'Data Set 1 DT1 12H',
    'F0H 41H dev 00H 00H 5BH 12H aaH bbH ccH ddH eeH ... ffH sum F7H',
    'For example, F0 41 10 00 00 5B 12 20 00 00 00 63 7D F7 sets the Tone Level to 99.',
  ].join('\n');
  await page.setInputFiles('.screen.active .mi-open input[type=file]', { name: 'xr9.txt', mimeType: 'text/plain', buffer: Buffer.from(text) });
  await page.locator('.screen.active button', { hasText: 'Add 4 to this profile' }).click();
  await page.locator('.screen.active .mi-view-format').click();
  const card = page.locator('.screen.active .mi-dec-blocks');
  await card.waitFor();
  const said = (await card.textContent()).replace(/\s+/g, ' ');
  assert.match(said, /2 dumps, unconfirmed/);
  assert.match(said, /Tone Common: 20 00 00 00, 3 bytes, 2 values laid out, asked for with rq1\./);
  assert.match(said, /Tone Filter: 20 00 01 00, 2 bytes, 2 values laid out/);
  assert.match(await page.locator('.screen.active .mi-add-format').textContent(), /2 dumps/);
  await page.locator('.screen.active .mi-add-format').click();
  assert.match(await page.textContent('.screen.active'), /Added 2 message shapes and 2 dumps to this profile, marked unconfirmed\. 4 parameters from the address map now send through dt1/);
  await page.locator('.tnode', { hasText: 'Bulk dumps' }).click();
  const dumps = (await page.locator('.screen.active').textContent()).replace(/\s+/g, ' ');
  assert.match(dumps, /Tone Common/);
  assert.match(dumps, /Tone Filter/);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('From the manual, dumps: a dump\'s table laid out, its packing proved by the manual\'s count, the dump added, and its order proved by the synth', async () => {
  const { page, errors } = await open('arturia-microfreak', '&synth=1');
  await shown(page, 15000);
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  const text = [
    'Request Program Transmit',
    'Status      Description',
    '1111 0000   System Exclusive (SysEx)',
    '0000 0001   DSI ID',
    '0010 1010   XR ID',
    '0000 0101   Request Program Transmit',
    '0000 00vv   Bank Number, 0 - 1',
    '0vvv vvvv   Program Number, 0 - 127',
    '1111 0111   End of Exclusive (EOX)',
    'Program Data Dump',
    'Status      Description',
    '1111 0000   System Exclusive (SysEx)',
    '0000 0001   DSI ID',
    '0010 1010   XR ID',
    '0000 0010   Program Data',
    '0000 00vv   Bank Number, 0 - 1',
    '0vvv vvvv   Program Number, 0 - 127',
    '0vvv vvvv   16 bytes expanded to 19 MIDI bytes in "packed MS bit" format',
    '1111 0111   End of Exclusive (EOX)',
    'Program Parameter Data',
    'Param  NRPN     Range    Description',
    '0      0        0 - 120  Osc Frequency, in semitones',
    '1      5        0 - 254  Mod Amount; -127 to +127',
    '2      9        0 - 127  Level',
    '5      12       0 - 127  Sub Drive',
  ].join('\n');
  await page.setInputFiles('.screen.active .mi-open input[type=file]', { name: 'xr.txt', mimeType: 'text/plain', buffer: Buffer.from(text) });
  await page.waitForSelector('.screen.active .mi-row');
  // Each row at its byte of the dump, with the NRPN that sets it live.
  await page.locator('.screen.active .mi-row', { hasText: 'Mod Amount' }).click();
  assert.match(await page.locator('.screen.active .mi-place').textContent(), /Byte 1 .*NRPN 5/);
  await page.locator('.screen.active button', { hasText: 'Add 4 to this profile' }).click();
  assert.match(await page.textContent('.screen.active'), /4 placed in the Program Parameter Data dump/);

  await page.locator('.screen.active .mi-view-format').click();
  const card = page.locator('.screen.active .mi-dec-dumps');
  assert.match(await card.textContent(), /✓ packing proved by the manual's count/);
  assert.match(await card.textContent(), /16 bytes are 19 packed seven in eight/);
  assert.match(await card.textContent(), /4 values laid out from Program Parameter Data/);
  // Not packed goes against the count.
  await card.locator('select[aria-label="Dump packing"]').selectOption('none');
  assert.match(await card.textContent(), /✗/);
  await card.locator('select[aria-label="Dump packing"]').selectOption('msb-low-first');
  assert.match(await page.locator('.screen.active .mi-add-format').textContent(), /1 dump/);
  await page.locator('.screen.active .mi-add-format').click();
  assert.match(await page.textContent('.screen.active'), /Added 2 message shapes and 1 dump to this profile/);
  await page.locator('.tnode', { hasText: 'Bulk dumps' }).click();
  assert.match(await page.locator('.screen.active').textContent(), /program/i);

  // The synth packs the other way round: the first byte's top bit highest. Mod Amount at 200 sets a
  // top bit; read lowest first, it lands on Sub Drive, at 131 and out of its range.
  await page.locator('.tnode', { hasText: 'Capture' }).click();
  const capture = page.locator('.screen.active .format-check');
  await capture.waitFor();
  await capture.locator('.fmt-listen').click();
  await page.evaluate(() => {
    const data = [24, 200, 10, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
    const wire = [];
    for (let g = 0; g < data.length; g += 7) {
      const group = data.slice(g, g + 7);
      wire.push(group.reduce((m, b, i) => m | (((b >> 7) & 1) << (6 - i)), 0));
      for (const b of group) wire.push(b & 0x7f);
    }
    const hex = (b) => b.map((x) => x.toString(16).toUpperCase().padStart(2, '0')).join(' ');
    window.__synthSends(hex([0xF0, 0x01, 0x2A, 0x02, 0x00, 0x05, ...wire, 0xF7]));
  });
  const proof = capture.locator('.fmt-pack');
  await proof.waitFor({ timeout: 10000 });
  assert.equal(await proof.getAttribute('data-verdict'), 'proved', await proof.textContent());
  assert.match(await proof.textContent(), /read with top bits highest first, all 4 values are in range\. Read the other way, Sub Drive at 131 \(0 to 127\)/);
  await capture.locator('.fmt-pack-keep', { hasText: 'with top bits highest first and mark it confirmed' }).click();
  assert.match(await capture.textContent(), /packed with top bits highest first, and marked confirmed on the synth/);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('Capture, message format: a value written and read back, and a byte the synth sends differently put right', async () => {
  const { page, errors } = await open('roland-gaia-sh01', '&synth=1');
  await shown(page, 20000);
  // A GAIA with an edit buffer: RQ1 answered with a DT1 of what is at the address, DT1 written into it.
  await page.evaluate(() => {
    const hex = (b) => b.map((x) => x.toString(16).toUpperCase().padStart(2, '0')).join(' ');
    const sum = (b) => (128 - (b.reduce((n, x) => n + x, 0) % 128)) % 128;
    window.__memory = {};
    window.__synth = (message) => {
      const b = message.split(' ').map((h) => parseInt(h, 16));
      if (b[1] !== 0x41 || b[2] !== 0x10 || hex(b.slice(3, 6)) !== '00 00 41') return [];
      const address = b.slice(7, 11);
      const key = hex(address);
      if (b[6] === 0x12) { window.__memory[key] = b[11]; return []; }
      if (b[6] !== 0x11) return [];
      const body = [...address, window.__memory[key] ?? 2];
      return [hex([0xF0, 0x41, 0x10, 0x00, 0x00, 0x41, 0x12, ...body, sum(body), 0xF7])];
    };
  });
  await page.locator('.tnode', { hasText: 'Capture' }).click();
  const card = page.locator('.screen.active .format-check');
  await card.waitFor();
  const chosen = await card.locator('select[aria-label="Parameter to write"]').inputValue();
  assert.match(chosen, /^tone1\./, 'a patch parameter is offered before the synth\'s own settings');
  await card.locator('.fmt-trip-go').click();
  const result = card.locator('.fmt-trip-result');
  await result.waitFor({ timeout: 15000 });
  assert.equal(await result.getAttribute('data-outcome'), 'written', await result.textContent());
  assert.match(await result.textContent(), /Read 2, wrote 3 with dt1, read back 3, put 2 back\. The change message works/);
  const memory = await page.evaluate(() => window.__memory);
  assert.deepEqual(Object.values(memory), [2], 'the value is put back');
  await card.locator('.fmt-trip-keep').click();
  assert.match(await card.textContent(), /marked confirmed by a round trip/);

  // A message from the synth one byte off the profile's DT1 (its command 13): named, and put right.
  await card.locator('.fmt-listen').click();
  await page.evaluate(() => window.__synthSends('F0 41 10 00 00 41 13 10 00 01 00 05 6A F7'));
  const near = card.locator('.fmt-msg.none', { hasText: 'Near' });
  await near.waitFor();
  assert.match(await near.textContent(), /Near dt1: dt1 has 12 where the synth sent 13 \(byte 7\)/);
  await near.locator('.fmt-fix').click();
  await card.locator('.fmt-msg.fits', { hasText: 'Fits, checksum right' }).waitFor();
  assert.match(await card.textContent(), /Put right from the synth's message/);
  assert.deepEqual(errors, []);
  await page.close();
});

await check('From the manual: added to a profile already open, only the names it does not have', async () => {
  const { page, errors } = await open('arturia-microfreak');
  await shown(page, 15000);
  const before = Number(/(\d+) params/.exec(await page.textContent('.profilecard'))[1]);
  await openManual(page);
  // The MicroFreak has a Spice already; the other five are new to it.
  await page.locator('.screen.active button', { hasText: 'Add 6 to this profile' }).click();
  assert.match(await page.textContent('.screen.active'), /Added 5 parameters to this profile; 1 it already has by name/);
  assert.equal(Number(/(\d+) params/.exec(await page.textContent('.profilecard'))[1]), before + 5);
  assert.deepEqual(errors, []);
  await page.close();
});

// A chart as a scanner gives one: a picture of the page, a little crooked, on greyish paper.
const SCANNED_ROWS = [[5, 'Glide Time'], [7, 'Volume'], [14, 'Osc Shape'], [71, 'Resonance'], [74, 'Filter Cutoff'], [102, 'Delay Feedback']]
  .map(([cc, name]) => ({ cc, name, range: '0-127', values: '' }));
const scanned = (rows, seed, curl = 0) => spoil(drawChart(rows, { dpi: 200 }).gray, { rotate: 1.3, noise: 8, paper: 238, seed, curl });

await check('From the manual, pictures: a scanned PDF read on this computer, straightened, its rows lit on it', async () => {
  const { page, errors, requested } = await open('no-such-profile');
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  const pdf = Buffer.from(imagePdf([scanned(SCANNED_ROWS, 3)], { dpi: 200 }));
  await page.setInputFiles('.screen.active .mi-open input[type=file]', { name: 'scanned.pdf', mimeType: 'application/pdf', buffer: pdf });
  await page.waitForSelector('.screen.active .mi-pictures');
  assert.match((await page.textContent('.screen.active')).replace(/\s+/g, ' '), /This page is a picture with no text/);
  assert.equal(await page.locator('.screen.active .mi-row').count(), 0, 'nothing read until asked');
  await page.locator('.screen.active button', { hasText: 'Read page 1 from the picture' }).click();
  // The reader starts (its worker, its engine and its English, from the build) and reads the page.
  await page.waitForSelector('.screen.active .mi-picnote', { timeout: 120000 });
  const text = (await page.textContent('.screen.active')).replace(/\s+/g, ' ');
  assert.match(text, /Page 1 was read from a picture/);
  for (const name of ['Glide Time', 'Volume', 'Resonance', 'Filter Cutoff']) assert.match(text, new RegExp(name), `${name} read`);
  // The page shown is the picture as the reader saw it, straightened, and the rows' boxes lie on it.
  const pic = await page.locator('.screen.active .mi-pic').boundingBox();
  assert.ok(pic.width > 300, `the picture shown ${pic.width} wide`);
  assert.match(await page.locator('.screen.active .mi-pagenote').textContent(), /straightened by 1\.[2-4]\u00b0/);
  const boxes = await page.locator('.screen.active .mi-hl').evaluateAll((els) => els.map((el) => el.getBoundingClientRect()).map((r) => ({ top: r.top, left: r.left, bottom: r.bottom })));
  assert.ok(boxes.length >= 5, `${boxes.length} rows lit`);
  assert.ok(boxes.every((b) => b.top >= pic.y - 2 && b.bottom <= pic.y + pic.height + 2 && b.left >= pic.x - 4), 'each box on the picture');
  assert.ok(boxes.every((b, i) => i === 0 || b.top > boxes[i - 1].top), 'the boxes run down the page');
  // The row picked says where it came from.
  await page.locator('.screen.active .mi-row', { hasText: 'Resonance' }).click();
  assert.match(await page.locator('.screen.active .mi-from').textContent(), /Read from the picture of page 1/);
  if (process.env.CE_SCAN_SHOT) await page.screenshot({ path: process.env.CE_SCAN_SHOT });
  await page.locator('.screen.active button', { hasText: /Start the profile from \d+ parameters/ }).click();
  await page.waitForFunction(() => /\d+ params/.test(document.querySelector('.profilecard')?.textContent ?? ''));
  // Nothing was fetched from anywhere but the page's own server.
  const elsewhere = requested.filter((url) => !/^(?:http:\/\/127\.0\.0\.1:|blob:|data:)/.test(url));
  assert.deepEqual(elsewhere, [], 'no request leaves the computer');
  assert.deepEqual(errors, []);
  await page.close();
});

await check('From the manual, pictures: two photographs opened together are two pages, a range of them read, a curled one flattened', async () => {
  const { page, errors } = await open('no-such-profile');
  await page.locator('.tnode', { hasText: 'From the manual' }).click();
  await page.setInputFiles('.screen.active .mi-open input[type=file]', [
    // The second a phone's photograph of a book: the page bows off the spine.
    { name: 'chart-2.png', mimeType: 'image/png', buffer: pngOf(scanned(SCANNED_ROWS.slice(3), 5, 30)) },
    { name: 'chart-1.png', mimeType: 'image/png', buffer: pngOf(scanned(SCANNED_ROWS.slice(0, 3), 4)) },
  ]);
  await page.waitForSelector('.screen.active .mi-pictures');
  assert.match((await page.textContent('.screen.active')).replace(/\s+/g, ' '), /chart-1\.png and 1 more · 2 pages/);
  assert.ok((await page.locator('.screen.active .mi-pic').boundingBox()).width > 300, 'the photograph shown before it is read');
  // A range first: from page 2 to the last, so page 2 alone, and page 1 left unread.
  await page.fill('.screen.active .mi-from-page', '2');
  await page.locator('.screen.active .mi-from-page').dispatchEvent('change');
  assert.equal(await page.inputValue('.screen.active .mi-to-page'), '2', 'to the last page');
  await page.locator('.screen.active .mi-read-range', { hasText: 'Read page 2' }).click();
  await page.waitForSelector('.screen.active .mi-picnote', { timeout: 120000 });
  assert.match((await page.textContent('.screen.active .mi-pictures')).replace(/\s+/g, ' '), /1 of 2 pages are pictures with no text still unread/);
  await page.locator('.screen.active .mi-readbtns button', { hasText: /^Read page 1\b/ }).first().click();
  await page.waitForSelector('.screen.active .mi-pictures', { state: 'detached', timeout: 120000 });
  await page.waitForSelector('.screen.active .mi-picnote');
  await page.locator('.screen.active .mi-seg button', { hasText: 'All pages' }).click();
  const rows = await page.locator('.screen.active .mi-row').allTextContents();
  // In page order, the pages in the order of their names.
  const at = (name) => rows.findIndex((r) => r.includes(name));
  assert.ok(at('Glide Time') >= 0 && at('Filter Cutoff') > at('Glide Time'), `rows: ${rows.join(' | ')}`);
  assert.match(rows[at('Filter Cutoff')], /p\.2/);
  assert.ok(at('Delay Feedback') > at('Filter Cutoff'), 'the curled page read in full');
  await page.locator('.screen.active .mi-row', { hasText: 'Filter Cutoff' }).click();
  assert.match(await page.locator('.screen.active .mi-pagenote').textContent(), /flattened where the page bowed/);
  assert.deepEqual(errors, []);
  await page.close();
});

await browser.close();
server.close();
if (failures.length) { console.log(`\n${failures.length} failure(s)`); process.exit(1); }
console.log('\nprofileDesigner: all checks passed');
