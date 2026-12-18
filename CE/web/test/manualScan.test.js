// The manual importer, S2 (utils/manualScan.js; docs/design/tier-3-moonshots.md §1): pages that are
// only a picture. A chart is drawn as a picture, spoiled the ways a scanner or a phone spoils one, and
// read back by the recogniser the editor carries (tesseract.js, from node_modules: no network).
//
// What is held, in the design's words: the name column comes out, and a number "either corrects itself
// or is reported as unreadable. Never silently wrong." So beyond how much is read, every test asks one
// thing of what was not read right: that the row says so, or that its number was left out.
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import * as pdfjs from 'pdfjs-dist/legacy/build/pdf.mjs';
import {
  conditionScan, encodePgm, evenPaper, grayImage, inkBlobs, measureCurl, mendPartNames, paperShade, removeLines, readScannedPage, renderPdfPageGray,
  sauvola, scanNotes, tesseractEngine, transformGray,
} from '../src/CE_Application/utils/manualScan.js';
import { candidatesToModel, closeManual, findCandidates, readManualPdf } from '../src/CE_Application/utils/manualImport.js';
import { buildVocabulary, repairNames } from '../src/CE_Application/utils/nameRepair.js';
import { profileNames } from '../scripts/generate-name-vocabulary.mjs';
import { drawChart, drawLines, localOcrWorker, spoil } from './support/scanFixture.js';
import { readMessageFormat } from '../src/CE_Application/utils/manualFormat.js';
import { imagePdf } from './support/pdfFixture.js';

const require = createRequire(import.meta.url);
const { createCanvas } = require('@napi-rs/canvas');
const HERE = path.dirname(fileURLToPath(import.meta.url));
const PROFILES = path.join(HERE, '..', '..', 'profiles', 'test');

const CHART = [
  [5, 'Glide Time'], [7, 'Volume'], [9, 'Osc Type', '0-3', '0: Saw, 1: Square, 2: Tri, 3: Sine'], [14, 'Osc Shape'],
  [19, 'Filter Envelope Amount'], [23, 'LFO Rate'], [64, 'Sustain Pedal', '0-127', '0-63: Off, 64-127: On'],
  [71, 'Resonance'], [74, 'Filter Cutoff'], [80, 'Arp On/Off'], [102, 'Delay Feedback'], [119, 'Noise Level'],
].map(([cc, name, range = '0-127', values = '']) => ({ cc, name, range, values }));

// How a scanner and a phone spoil a page. "phone": a photograph at 150 dpi, turned, soft, faded,
// yellowed, in a shadow and grainy; "fax": 105 dpi and soft, past what the recogniser reads well;
// "curled": a page bowing off a book's spine, its sides 90 pixels lower than its middle at the foot,
// as it is (read unflattened it lost two names and three CCs) and photographed crooked as well;
// "into the spine": a book's page falling away into the gutter at its right, squeezed toward it as
// well; "folded": a sharp bend, the part past it dropping in a straight line; "creased": a fold's
// shadow twenty pixels across struck through the print (it took the top half off every letter it
// crossed, and "Resonance" with them), and a thinner one on a turned and grainy page.
const SPOILED = {
  clean: {},
  turned: { rotate: 2.2 },
  faded: { contrast: 0.35, paper: 215, noise: 25, light: 0.5 },
  phone: { rotate: -1.5, scale: 0.5, blur: 3, contrast: 0.6, paper: 230, light: 0.35, noise: 18 },
  fax: { scale: 0.35, blur: 2 },
  curled: { curl: 90 },
  'curled and turned': { curl: 130, rotate: 1.5, noise: 12, paper: 235 },
  'into the spine': { spine: 120, squeeze: 120, rotate: 1 },
  folded: { fold: { at: 0.45, drop: 120 } },
  creased: { crease: { y: 0.6, slope: -0.03, dark: 0.6, width: 10 } },
  'creased and turned': { crease: { y: 0.3, slope: 0.08, dark: 0.5, width: 8 }, rotate: 1, noise: 10, paper: 235 },
};

let ocr = null;
before(async () => {
  const { worker, PSM } = await localOcrWorker();
  ocr = { worker, engine: tesseractEngine(worker, PSM) };
});
after(async () => { await ocr?.worker.terminate(); });

/** A page read from its picture, as S1's pages, and the rows read from it with their notes. */
async function readPicture(gray, engine = ocr.engine) {
  const read = await readScannedPage(gray, engine);
  const pages = [{ number: 1, width: read.width, height: read.height, imageOnly: true, scanned: true, lines: read.lines }];
  return { read, pages, rows: scanNotes(findCandidates(pages).rows, pages) };
}

function distance(a, b) {
  const d = Array.from({ length: a.length + 1 }, (_, i) => [i, ...new Array(b.length).fill(0)]);
  for (let j = 1; j <= b.length; j += 1) d[0][j] = j;
  for (let i = 1; i <= a.length; i += 1) {
    for (let j = 1; j <= b.length; j += 1) d[i][j] = Math.min(d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
  }
  return d[a.length][b.length];
}

/**
 * How a reading compares with the chart it was drawn from. `named` rows have a printed name exactly,
 * `numbered` a printed row's name and CC both. `wrong` are the silent errors: a CC no row with a name
 * like it is printed with, and a reading like no printed name at all that nothing flags. (A chart may
 * print a name more than once, "Fine" under each oscillator, so a row is matched on both.)
 */
function score(rows, chart) {
  let named = 0;
  let numbered = 0;
  const wrong = [];
  const like = (row, e) => distance(row.name.toLowerCase(), e.name.toLowerCase()) / Math.max(e.name.length, 1) <= 0.5;
  for (const row of rows) {
    const similar = chart.filter((e) => like(row, e));
    if (!similar.length) {
      if (!row.notes.length && row.accepted) wrong.push(`read ${JSON.stringify(row.name)}, which the chart does not print, unflagged`);
      continue;
    }
    if (chart.some((e) => e.name === row.name)) named += 1;
    if (row.cc == null) continue;
    if (!similar.some((e) => e.cc === row.cc)) wrong.push(`${row.name}: CC ${row.cc}, printed ${similar.map((e) => e.cc).join(' or ')}`);
    else if (chart.some((e) => e.cc === row.cc && e.name === row.name)) numbered += 1;
  }
  return { named, numbered, wrong };
}

// --- The conditioning, without the recogniser ---------------------------------------------------------

test('a crooked page is straightened by the turn its baselines show', () => {
  const { gray } = drawChart(CHART, { dpi: 200 });
  for (const turn of [-3, 2.2, 0.6]) {
    const { angle } = conditionScan(spoil(gray, { rotate: turn }));
    assert.ok(Math.abs(angle + turn) <= 0.3, `turned ${turn} degrees, straightened by ${angle}`);
  }
  assert.equal(conditionScan(gray).angle, 0, 'a straight page is left as it is');
});

test('a curled page is flattened by the bow its lines show and turned by what its columns show; a flat one left as it was', () => {
  const { gray } = drawChart(CHART, { dpi: 300 });
  assert.equal(conditionScan(gray).curl, 0, 'a flat page');
  assert.equal(conditionScan(spoil(gray, { rotate: 2.2 })).curl, 0, 'a crooked page is turned, not bent');
  assert.equal(conditionScan(spoil(gray, { contrast: 0.35, paper: 215, noise: 25, light: 0.5 })).curl, 0, 'a faded one');
  for (const [curl, turn] of [[40, 3], [60, 1], [90, 0], [130, -2]]) {
    const page = conditionScan(spoil(gray, { curl, rotate: turn }));
    assert.ok(page.curl > curl * 0.8, `curled ${curl}: flattened by ${page.curl}`);
    // The turn its columns say, not the one its bowed rows looked like (up to 6 degrees off).
    assert.ok(Math.abs(page.angle + turn) <= 0.5, `curled ${curl}, turned ${turn}: straightened by ${page.angle}`);
    // Flattened, the lines run level: what is left to find is less than is worth undoing.
    const again = measureCurl(page.blobs, page.ink.width, page.ink.height);
    assert.equal(again.amount, 0, `curled ${curl}: ${again.measured?.toFixed(1)} pixels of bow left`);
  }
});

test('a line through the print is taken out, and the strokes of the letters it crosses kept', () => {
  // A letter H, its bar level with a line that runs across the page through it.
  const ink = grayImage(300, 60, 255);
  const dot = (x, y) => { ink.data[y * 300 + x] = 0; };
  for (let y = 10; y < 50; y += 1) for (const x of [100, 101, 102, 103, 130, 131, 132, 133]) dot(x, y);
  for (let y = 28; y < 33; y += 1) for (let x = 0; x < 300; x += 1) dot(x, y);
  const { ink: out, removed } = removeLines(ink);
  const at = (x, y) => out.data[y * 300 + x];
  assert.ok(removed > 0);
  assert.equal(at(20, 30), 255, 'the line beside the letter is gone');
  assert.equal(at(115, 30), 255, 'and between its strokes');
  assert.equal(at(101, 30), 0, 'the strokes it crossed are whole');
  assert.equal(at(131, 30), 0);
  // A page of print with no line has nothing taken out.
  const { gray } = drawChart(CHART, { dpi: 300 });
  assert.equal(removeLines(conditionScan(gray).ink).removed, 0);
});

test('a crease\'s shadow is divided out along the rows: the letters under it as dark as anywhere', () => {
  const { gray } = drawChart(CHART, { dpi: 300 });
  const creased = spoil(gray, { crease: { y: 0.5, dark: 0.6, width: 10 } });
  const even = evenPaper(creased);
  const row = Math.round(gray.height * 0.5);
  // Paper under the crease's darkest row, beside the print, comes back to the paper's shade.
  assert.ok(creased.data[row * gray.width + 20] < 120, 'dark under the crease');
  assert.ok(even.data[row * gray.width + 20] > 230, `${even.data[row * gray.width + 20]} after`);
});

test('text is brought to the size the recogniser reads, and left alone near it', () => {
  const { gray } = drawChart(CHART, { dpi: 300 });
  assert.equal(conditionScan(gray).scale, 1, 'ten-point text at 300 dpi is the size already');
  const small = conditionScan(spoil(gray, { scale: 0.4 }));
  assert.ok(small.scale > 2 && small.scale < 3, `120 dpi scaled by ${small.scale}`);
  const big = conditionScan(spoil(gray, { scale: 2 }));
  assert.ok(big.scale > 0.4 && big.scale < 0.65, `600 dpi scaled by ${big.scale}`);
});

test('ink is told from paper under a shadow and on yellowed paper, and the grain left out', () => {
  const { gray } = drawChart(CHART, { dpi: 200 });
  const shaded = spoil(gray, { contrast: 0.5, paper: 210, light: 0.6, noise: 20 });
  const { ink } = conditionScan(shaded);
  // The corner the shadow is darkest in, below the chart, is paper.
  let dark = 0;
  const x0 = Math.floor(ink.width * 0.75);
  const y0 = ink.height - 30;
  for (let y = y0; y < ink.height; y += 1) for (let x = x0; x < ink.width; x += 1) if (ink.data[y * ink.width + x] === 0) dark += 1;
  assert.ok(dark < (ink.width - x0) * 30 * 0.002, `${dark} specks in the shadowed corner`);
  // And the text is all there: about as many characters as the clean page has.
  const clean = inkBlobs(sauvola(gray, { radius: 25 })).filter((b) => b.y1 - b.y0 >= 5).length;
  const found = inkBlobs(ink).filter((b) => b.y1 - b.y0 >= 5).length;
  assert.ok(Math.abs(found - clean) <= clean * 0.1, `${found} characters where the clean page has ${clean}`);
});

test('the corners a turn uncovers are filled with the page\'s paper, not white', () => {
  const page = grayImage(200, 100, 200);
  assert.equal(paperShade(page), 200);
  const turned = transformGray(page, { degrees: 5, fill: paperShade(page) });
  assert.equal(turned.data[0], 200, 'the uncovered corner');
  assert.ok(turned.width > 200 && turned.height > 100, 'and the whole page kept');
});

test('a picture goes to the recogniser as a PGM', () => {
  const pgm = encodePgm(grayImage(3, 2, 7));
  assert.equal(new TextDecoder().decode(pgm.subarray(0, 11)), 'P5\n3 2\n255\n');
  assert.deepEqual([...pgm.subarray(11)], [7, 7, 7, 7, 7, 7]);
});

// --- Numbers read twice, by a recogniser that says what it is told to -----------------------------------

/** An engine that reads a page as `words` and each number, read again alone, as `again(text)`. */
function scriptedEngine(words, again) {
  return {
    async recognize(_pgm, { digits = false } = {}) {
      if (!digits) return { words };
      const text = this.asked.shift();
      const answer = again(text);
      return { words: answer ? [{ text: answer.text, confidence: answer.confidence, bbox: [0, 0, 10, 10], baseline: 10, size: 30 }] : [] };
    },
    asked: [],
  };
}

test('a number read twice: kept where both agree, put right with a note, or left out and said', async () => {
  const line = (y, cells) => cells.map(([x, text, confidence = 95]) => ({ text, confidence, bbox: [x, y - 24, x + 14 * text.length, y], baseline: y, size: 30 }));
  const words = [
    ...line(60, [[40, 'Control'], [150, 'Change'], [260, 'List']]),
    ...line(110, [[40, 'CC#'], [200, 'Parameter']]),
    ...line(160, [[40, '74'], [200, 'Filter'], [290, 'Cutoff']]),
    ...line(210, [[40, 'O3'], [200, 'Glide'], [290, 'Time']]),
    ...line(260, [[40, '\u00a9'], [200, 'Volume']]),
    ...line(310, [[40, '71'], [200, 'Resonance']]),
    ...line(360, [[40, '12'], [200, 'Fiiter', 40], [290, 'Envelope']]),
  ];
  const engine = scriptedEngine(words, (text) => ({
    74: { text: '74', confidence: 96 }, O3: { text: '03', confidence: 90 }, '\u00a9': { text: '9', confidence: 92 },
    71: { text: '11', confidence: 93 }, 12: null,
  })[text]);
  // The scripted engine hears which word is read again from the order the page gives them.
  engine.asked = words.filter((w) => /^(?:74|O3|\u00a9|71|12)$/.test(w.text)).map((w) => w.text);
  // A blank page: the words are the scripted engine's, and no ink is there that they leave unread.
  const { rows } = await readPicture(grayImage(900, 420, 255), engine);
  const by = Object.fromEntries(rows.map((r) => [r.name, r]));

  assert.equal(by['Filter Cutoff'].cc, 74);
  assert.deepEqual(by['Filter Cutoff'].notes.filter((n) => /number/i.test(n)), [], 'both readings agree: nothing to say');
  assert.equal(by['Glide Time'].cc, 3, '"O3" is "03" read as a number');
  assert.match(by['Glide Time'].notes.join(' '), /Read \u201cO3\u201d at first and \u201c03\u201d as a number/);
  assert.equal(by.Volume.cc, 9, 'a mark the first reading could not place, plainly a 9 alone');
  assert.match(by.Volume.notes.join(' '), /at first/);
  // 71 one way and 11 the other: neither is used.
  assert.equal(by.Resonance.cc, null);
  assert.match(by.Resonance.notes.join(' '), /could not be read for certain \(\u201c71\u201d, or \u201c11\u201d\)/);
  // Read once, and nothing the second time: not used.
  const envelope = rows.find((r) => /Envelope/.test(r.name));
  assert.equal(envelope.cc, null);
  // A word the recogniser was unsure of is named, and one this unsure starts unticked.
  assert.match(envelope.notes.join(' '), /Hard to read on the picture: \u201cFiiter\u201d/);
  assert.equal(envelope.accepted, false);
  assert.ok(rows.every((r) => r.scanned), 'every row knows it came from a picture');
});

// --- Pictures of charts, read ------------------------------------------------------------------------

for (const [name, spoiling] of Object.entries(SPOILED)) {
  test(`a chart in a picture, ${name}: names and CCs come out, and nothing is silently wrong`, async (t) => {
    const { gray } = drawChart(CHART, { dpi: 300 });
    const { rows, read } = await readPicture(spoil(gray, spoiling));
    const { named, numbered, wrong } = score(rows, CHART);
    t.diagnostic(`${name}: turned back ${read.angle}\u00b0, flattened ${read.curl}, scaled ${read.scale.toFixed(2)}; ${rows.length} rows, ${named} names and ${numbered} CCs of ${CHART.length} exactly`);
    assert.deepEqual(wrong, [], 'nothing wrong that the row does not say');
    // How many is the lesser half, and it depends on the face the chart is set in: the system's
    // sans-serif, Liberation Sans here and Arial on Windows, which the recogniser reads differently
    // (Arial's clean chart: 11 CCs where Liberation's gives 12). The marks are what every face tried
    // reaches (CE_SCAN_FONT: Liberation Sans, DejaVu Sans, Inter, FreeSans; Inter is the hardest, at
    // 10 CCs on a clean page). None of them reads anything silently wrong: that is the rule.
    const want = { phone: [7, 7], fax: [0, 0] }[name] ?? [10, 9];
    assert.ok(named >= want[0], `${named} names read exactly`);
    assert.ok(numbered >= want[1], `${numbered} CCs read exactly`);
  });
}

test('a scanned PDF: its picture pages drawn, read, and made a profile that stays unverified', async () => {
  const { gray } = drawChart(CHART, { dpi: 200 });
  const bytes = imagePdf([spoil(gray, { rotate: 1.2, noise: 10, paper: 235 })], { dpi: 200, title: 'Synth Manual' });
  const manual = await readManualPdf(bytes, { pdfjs });
  assert.ok(manual.ok);
  assert.deepEqual(manual.imageOnlyPages, [1], 'no text: a picture');
  assert.equal(findCandidates(manual.pages).rows.length, 0, 'and nothing read until it is read as one');
  const drawn = await renderPdfPageGray(manual.doc, 1, { createCanvas });
  assert.equal(drawn.dpi, 300);
  const read = await readScannedPage(drawn.gray, ocr.engine);
  manual.pages[0] = { ...manual.pages[0], scanned: true, width: read.width, height: read.height, lines: read.lines };
  const rows = scanNotes(findCandidates(manual.pages).rows, manual.pages);
  closeManual(manual);
  const { numbered, wrong } = score(rows, CHART);
  assert.deepEqual(wrong, []);
  assert.ok(numbered >= 9, `${numbered} of ${CHART.length} CCs read exactly`);
  // Each row's box lies on the picture it was read from.
  for (const row of rows) {
    const [x0, y0, x1, y1] = row.bbox;
    assert.ok(x0 >= 0 && y0 >= 0 && x1 <= read.width && y1 <= read.height && x1 > x0 && y1 > y0, `${row.name}'s box`);
  }
  const out = candidatesToModel(rows, { label: 'Synth', file: 'manual.pdf', title: 'Synth Manual', pictures: [1] });
  assert.ok(out.ok, out.errors?.join('; '));
  const params = out.profile.scopes.global.parameters;
  assert.equal(params.length, rows.filter((r) => r.accepted).length);
  for (const p of params) {
    assert.equal(p.provenance.source, 'imported');
    assert.ok(Object.values(p.provenance.verified ?? {}).every((v) => v === false || v === null), `${p.id} is not verified`);
    assert.equal(p.source.page, 1);
  }
  assert.match(out.profile.sources[0].notes, /Page 1 was a picture, read by OCR \(S2\)/);
  assert.equal(out.profile.completeness, 'structural-only');
});

// --- The answer key ----------------------------------------------------------------------------------

/** Rows of a CC profile a one-line chart can print: a name that fits its column, a CC, a range. */
function chartRowsOf(profile) {
  const recipes = new Map((profile.messageRecipes ?? []).map((r) => [r.id, r]));
  const out = [];
  for (const p of profile.parameters ?? []) {
    const recipe = recipes.get(p.messageRecipe);
    if (recipe?.kind !== 'cc' || !Number.isInteger(recipe.controller) || recipe.controller > 119) continue;
    if (!/^[\x20-\x7e]+$/.test(p.name) || p.name.length > 26) continue;
    const range = p.range && p.range.max <= 127 ? `${p.range.min}-${p.range.max}` : '0-127';
    out.push({ cc: recipe.controller, name: p.name, range, values: '' });
  }
  return out;
}

test('the answer key: charts from the repository\'s CC profiles, as slightly crooked scans, read back', async (t) => {
  const files = readdirSync(PROFILES).filter((f) => f.endsWith('.ceditor-device.json')).sort();
  // Every twelfth profile with a chart worth the name, its first thirty rows: the recogniser takes a
  // second or so a page, and the whole library is S1's to read back.
  const charts = files.map((f) => [f, chartRowsOf(JSON.parse(readFileSync(path.join(PROFILES, f), 'utf8')))])
    .filter(([, rows]) => rows.length >= 8).filter((_, i) => i % 12 === 0).map(([f, rows]) => [f, rows.slice(0, 30)]);
  let printed = 0;
  let named = 0;
  let numbered = 0;
  let mended = 0;
  const wrong = [];
  const marred = [];
  const allNames = profileNames(PROFILES);
  for (const [file, chart] of charts) {
    const { gray } = drawChart(chart, { dpi: 240 });
    const { rows } = await readPicture(spoil(gray, { rotate: 0.8, noise: 10, paper: 240, light: 0.15, seed: printed + 1 }));
    // Mended against the words of every OTHER profile: this chart's own names would be the answer.
    const vocabulary = buildVocabulary(allNames.filter((entry) => entry.file !== file).map((entry) => entry.names));
    const before = rows.map((row) => row.name);
    repairNames(rows, vocabulary);
    rows.forEach((row, i) => {
      if (row.name === before[i]) return;
      if (chart.some((entry) => entry.name === row.name)) mended += 1;
      // A name read right and then changed is the one failure a mend may not have.
      if (chart.some((entry) => entry.name === before[i])) marred.push(`${file}: ${before[i]} -> ${row.name}`);
      assert.ok(row.notes.some((note) => /^Read \u201c.*other profiles use/.test(note)), `${row.name} says what was read`);
    });
    const s = score(rows, chart);
    printed += chart.length;
    named += s.named;
    numbered += s.numbered;
    wrong.push(...s.wrong.map((w) => `${file}: ${w}`));
    if (process.env.SHOW_MISSED) {
      const missed = chart.filter((e) => !rows.some((r) => r.name === e.name));
      if (missed.length) t.diagnostic(`${file}: ${missed.map((e) => `${e.cc} ${e.name} [${rows.find((r) => distance(r.name.toLowerCase(), e.name.toLowerCase()) <= 4)?.name ?? '-'}]`).join('; ')}`);
    }
  }
  t.diagnostic(`${charts.length} charts, ${printed} rows printed: ${named} names and ${numbered} CCs read exactly, ${wrong.length} silently wrong; ${mended} names mended, ${marred.length} marred`);
  assert.ok(charts.length >= 10, `${charts.length} charts`);
  assert.deepEqual(marred, [], 'a name read right is never changed');
  assert.deepEqual(wrong.slice(0, 20), [], `${wrong.length} rows silently wrong`);
  // Measured at 91% names and 90% CCs here (2026-12-17); the margin is for another platform's fonts.
  assert.ok(named / printed >= 0.85, `${named} of ${printed} names read exactly`);
  assert.ok(numbered / printed >= 0.82, `${numbered} of ${printed} CCs read exactly with their names`);
});

// --- Addresses off a picture (S4) ------------------------------------------------------------------------

const ADDRESSES = [
  ['00 00', 'Patch Level'], ['00 01', 'Patch Pan'], ['00 08', 'Osc Wave'], ['00 0B', 'Osc Pitch'], ['00 0D', 'Osc Detune'],
  ['00 10', 'Filter Type'], ['00 1B', 'Filter Cutoff'], ['00 1D', 'Resonance'], ['00 28', 'Env Attack'], ['00 2B', 'Env Decay'],
  ['00 3D', 'Env Sustain'], ['00 4B', 'Env Release'], ['00 5D', 'Lfo Rate'], ['00 6B', 'Lfo Depth'], ['01 00', 'Delay Level'],
].map(([cc, name]) => ({ cc, name, range: '0-127', values: '' }));

test('an address table off a picture: every address read is the one printed, or is left out and says so', async (t) => {
  // Measured 2026-12-17: 12 of 15 clean and 9 turned in Liberation Sans, the rest left out (a D the hex
  // reading was unsure of, mostly); in Arial, on Windows, 5 clean. How many is the lesser half, and the
  // face decides most of it; that none is wrong is the rule.
  const least = { clean: 4, turned: 3 };
  for (const [kind, how] of Object.entries({ clean: {}, turned: { rotate: 1.6, noise: 10, paper: 236 } })) {
    const { gray } = drawChart(ADDRESSES, { title: 'Patch Parameter Address Map', header: ['Address', 'Parameter', 'Range', ''] });
    const { rows } = await readPicture(spoil(gray, { ...how, seed: 7 }));
    let read = 0;
    for (const want of ADDRESSES) {
      const row = rows.find((r) => r.name === want.name);
      if (!row?.address) continue;
      const got = row.address.bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
      assert.equal(got, want.cc, `${kind}: ${want.name} read ${got} for ${want.cc}`);
      read += 1;
    }
    // A row that came back without its address says why.
    for (const row of rows.filter((r) => !r.address)) assert.match(row.notes.join(' '), /address|left out/i, `${kind}: ${row.name}`);
    t.diagnostic(`${kind}: ${read} of ${ADDRESSES.length} addresses read, none wrong`);
    assert.ok(read >= least[kind], `${kind}: ${read} of ${ADDRESSES.length}`);
  }
});

// A manual's message diagrams, the three ways they are printed: across a line with an H on each byte
// (Roland's), down a table a byte a row, and across a line with commas (Yamaha's). Written for this
// test; the D-50's model ID is the one its manual gives.
const DIAGRAM_PAGES = {
  across: [
    'Roland Exclusive Messages',
    'Data Set 1 DT1 (12H)',
    'F0H 41H dev 14H 12H aaH bbH ccH ddH ... eeH sum F7H',
    'Request Data 1 RQ1 (11H)',
    'F0H 41H dev 14H 11H aaH bbH ccH ssH ttH uuH sum F7H',
    'The model ID of the D-50 is 14H.',
    'Example: F0 41 10 14 12 00 00 00 18 68 F7',
  ],
  table: [
    'Data Set 1 DT1 (12H)',
    'Byte   Explanation',
    'F0H   Exclusive status',
    '41H   ID number (Roland)',
    'dev   device ID (dev: 10H - 1FH)',
    '00H   model ID #1 (SH-09)',
    '0BH   model ID #2 (SH-09)',
    '12H   command ID (DT1)',
    'aaH   address MSB',
    'bbH   address LSB',
    'ddH   data',
    'sum   checksum',
    'F7H   EOX (End Of Exclusive)',
    'Example: F0 41 10 00 0B 12 01 00 4F 30 F7',
  ],
  commas: [
    'Message Type   Data',
    'Parameter Change   F0, 43, 1n, 7F, 1C, ah, am, al, dt, F7',
    'Bulk Dump   F0, 43, 0n, 7F, 1C, bh, bl, ah, am, al, dt, cc, F7',
    'Bulk Request   F0, 43, 2n, 7F, 1C, ah, am, al, F7',
    'n: Device Number',
  ],
};

// Arial on Windows, through a phone's photo, read Yamaha's bl as bi: a byte the message does not have.
test('a part name read with a look-alike letter is put back only where the naming beside it says what it was', () => {
  const line = (t) => mendPartNames(t.split(' ')).join(' ');
  assert.equal(line('F0, 43, 0n, 7F, 1C, bh, bi, ah, am, a1, dt, cc, F7'), 'F0, 43, 0n, 7F, 1C, bh, bl, ah, am, al, dt, cc, F7');
  assert.equal(line('F0H 41H dev 14H 11H aaH bbH ccH ssH tH uuH sum F7H'), 'F0H 41H dev 14H 11H aaH bbH ccH ssH ttH uuH sum F7H');
  // With no high or middle part beside it, an i is left as read.
  assert.equal(line('F0, 43, 1n, 7F, 1C, bi, dt, F7'), 'F0, 43, 1n, 7F, 1C, bi, dt, F7');
  assert.equal(line('F0, 43, 1n, 7F, 1C, ah, di, F7'), 'F0, 43, 1n, 7F, 1C, ah, di, F7');
});

test('message diagrams off a picture: every message read is the one printed, or is left out', async (t) => {
  // Measured 2026-12-18 in four faces (Liberation Sans, DejaVu Sans, FreeSans, Inter): each clean page
  // gave at least one message, most all of them; a phone's photo of a table gave none. A byte the
  // second reading is unsure of is a "?", and its message is left out; that none is wrong is the rule.
  const spoils = { clean: {}, turned: { rotate: 2.2 }, faded: { contrast: 0.45, paper: 230 }, phone: { scale: 0.5, blur: 2, noise: 18, light: 0.3, rotate: 1 } };
  for (const [style, text] of Object.entries(DIAGRAM_PAGES)) {
    const truth = readMessageFormat([{ number: 1, lines: text.map((line, i) => ({ line: i + 1, text: line })) }]);
    assert.ok(truth.shapes.length >= 1, `${style}: the page as printed has its messages`);
    for (const [kind, how] of Object.entries(spoils)) {
      const { gray } = drawLines(text, { bold: [0] });
      const read = await readScannedPage(spoil(gray, { ...how, seed: 5 }), ocr.engine);
      const got = readMessageFormat([{ number: 1, scanned: true, lines: read.lines }]);
      for (const shape of got.shapes) {
        const want = truth.shapes.find((s) => s.id === shape.id);
        assert.ok(want, `${style}, ${kind}: no message ${shape.id} is printed (${shape.template.join(' ')})`);
        assert.deepEqual(shape.template, want.template, `${style}, ${kind}: ${shape.id}`);
      }
      if (got.modelId?.bytes) assert.deepEqual(got.modelId.bytes, truth.modelId.bytes, `${style}, ${kind}: model ID`);
      if (got.checksum?.id) assert.equal(got.checksum.id, truth.checksum?.id, `${style}, ${kind}: checksum`);
      t.diagnostic(`${style}, ${kind}: ${got.shapes.length} of ${truth.shapes.length} messages`);
      if (kind === 'clean') assert.ok(got.shapes.length >= 1, `${style}: a clean page gives a message`);
    }
  }
});
