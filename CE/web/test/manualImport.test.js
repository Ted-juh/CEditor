// The manual importer, S1 (utils/manualImport.js; docs/design/tier-3-moonshots.md §1): names, groups,
// option labels and CC numbers read from a manual's text, every one a candidate, none verified.
//
// The PDFs are written here (support/pdfFixture.js textPdf) and read through pdf.js, as the editor
// reads a manual. The answer key is in the tree: charts printed from the repository's own CC-based
// device profiles are read back and compared with the profiles they were printed from.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import * as pdfjs from 'pdfjs-dist/legacy/build/pdf.mjs';
import {
  addCandidatesToModel, candidatesToModel, findCandidates, readControllerNumber, readManualPdf,
  readManualText, readOptions, readRange, sha256Hex,
} from '../src/CE_Application/utils/manualImport.js';
import { resolveModel, resolveParams } from '../src/CE_Application/generated/dpd/resolve.mjs';
import { buildLegacyProfile } from '../src/CE_Application/generated/dpd/emit-legacy-core.mjs';
import { textPdf } from './support/pdfFixture.js';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const PROFILES = path.join(HERE, '..', '..', 'profiles', 'test');

const readPdf = async (bytes) => {
  const manual = await readManualPdf(bytes, { pdfjs });
  assert.equal(manual.ok, true, manual.error);
  return manual;
};

/** A chart page: a header, then rows of CC, name, range and values at fixed columns. */
const COLUMNS = { cc: 50, name: 90, range: 300, values: 360 };
function chartRuns(rows, { top = 60, header = true } = {}) {
  const runs = [];
  let y = top;
  if (header) {
    runs.push({ x: COLUMNS.cc, y, text: 'CC#' }, { x: COLUMNS.name, y, text: 'Parameter' }, { x: COLUMNS.range, y, text: 'Range' }, { x: COLUMNS.values, y, text: 'Values' });
    y += 18;
  }
  for (const row of rows) {
    if (row.heading) {
      y += 6;
      runs.push({ x: COLUMNS.cc, y, text: row.heading, size: 12 });
      y += 16;
      continue;
    }
    if (row.cc != null) runs.push({ x: COLUMNS.cc, y, text: String(row.cc) });
    runs.push({ x: COLUMNS.name, y, text: row.name });
    if (row.range) runs.push({ x: COLUMNS.range, y, text: row.range });
    y += 13;
    for (const option of row.options ?? []) {
      runs.push({ x: COLUMNS.values, y: y - 13, text: `${option.value}: ${option.label}` });
      y += 13;
    }
    if (row.options?.length) y -= 13;
  }
  return runs;
}

test('a controller number, a range and options are read the ways charts print them', () => {
  assert.deepEqual(readControllerNumber('74'), { n: 74, marked: false });
  assert.deepEqual(readControllerNumber('CC#74'), { n: 74, marked: true });
  assert.deepEqual(readControllerNumber('cc 7'), { n: 7, marked: true });
  assert.deepEqual(readControllerNumber('74 (4Ah)'), { n: 74, marked: true });
  assert.deepEqual(readControllerNumber('4AH'), { n: 74, marked: false, hex: true });
  assert.equal(readControllerNumber('74 (4Bh)'), null, 'a hex echo that disagrees is not a controller number');
  assert.equal(readControllerNumber('Cutoff'), null);

  assert.deepEqual(readRange('0-127'), { min: 0, max: 127 });
  assert.deepEqual(readRange('0 \u2013 127'), { min: 0, max: 127 });
  assert.deepEqual(readRange('-64 - +63'), { min: -64, max: 63 });
  assert.deepEqual(readRange('(32 - 127)'), { min: 32, max: 127 });
  assert.deepEqual(readRange('+/-63'), { min: -63, max: 63 });
  assert.equal(readRange('127-0'), null);

  assert.deepEqual(readOptions('0: Saw, 1: Square, 2: Triangle'), [
    { wire: 0, label: 'Saw' }, { wire: 1, label: 'Square' }, { wire: 2, label: 'Triangle' },
  ]);
  assert.deepEqual(readOptions('0-63: Off, 64-127: On'), [{ wire: 0, label: 'Off', to: 63 }, { wire: 64, label: 'On', to: 127 }]);
  assert.deepEqual(readOptions('0=Off 1=On'), [{ wire: 0, label: 'Off' }, { wire: 1, label: 'On' }]);
  assert.equal(readOptions('Set this to 1: the synth then waits for clock.'), null, 'prose with a colon is not options');
});

test('a chart in a text PDF: rows by their columns, groups from headings, options on lines of their own', async () => {
  const bytes = textPdf([[
    { x: 50, y: 30, text: 'Control Change List', size: 16 },
    ...chartRuns([
      { heading: 'OSCILLATOR' },
      { cc: 9, name: 'Osc Type', range: '0-3', options: [{ value: 0, label: 'Saw' }, { value: 1, label: 'Square' }, { value: 2, label: 'Triangle' }, { value: 3, label: 'Noise' }] },
      { cc: 14, name: 'Osc Shape', range: '0-127' },
      { heading: 'FILTER' },
      { cc: 74, name: 'Cutoff', range: '0-127' },
      { cc: 71, name: 'Resonance', range: '0-127' },
    ]),
  ]], { title: 'Test MIDI Implementation' });
  const manual = await readPdf(bytes);
  assert.equal(manual.title, 'Test MIDI Implementation');
  const { rows } = findCandidates(manual.pages);
  assert.deepEqual(rows.map((r) => [r.group, r.name, r.cc]), [
    ['OSCILLATOR', 'Osc Type', 9], ['OSCILLATOR', 'Osc Shape', 14], ['FILTER', 'Cutoff', 74], ['FILTER', 'Resonance', 71],
  ]);
  assert.deepEqual(rows[0].options.map((o) => [o.wire, o.label]), [[0, 'Saw'], [1, 'Square'], [2, 'Triangle'], [3, 'Noise']]);
  assert.deepEqual(rows[0].range, { min: 0, max: 3 });
  // Each row knows where on the page it was read, for the review screen to highlight.
  for (const row of rows) {
    assert.equal(row.page, 1);
    assert.equal(row.bbox.length, 4);
    assert.ok(row.bbox[0] >= COLUMNS.cc - 1 && row.bbox[2] > row.bbox[0] && row.bbox[3] > row.bbox[1]);
  }
  assert.ok(rows[0].bbox[1] < rows[1].bbox[1], 'rows run down the page');
  assert.equal(rows[0].table, 'Control Change List');
});

test('a hostile chart: split across a page break, one row wrong, one parameter the chart leaves out', async () => {
  const first = chartRuns([
    { heading: 'FILTER' },
    { cc: 74, name: 'Cutoff', range: '0-127' },
    { cc: 200, name: 'Drive', range: '0-127' },
  ], { top: 760 });
  const second = chartRuns([{ cc: 71, name: 'Resonance', range: '0-127' }, { cc: 123, name: 'All Notes Off' }], { top: 50, header: false });
  const manual = await readPdf(textPdf([[{ x: 50, y: 700, text: 'Control Change List', size: 16 }, ...first], second]));
  const { rows } = findCandidates(manual.pages);
  // Envelope Amount is on the synth and not in this chart: nothing is invented for it.
  assert.deepEqual(rows.map((r) => r.name), ['Cutoff', 'Drive', 'Resonance', 'All Notes Off']);
  const byName = Object.fromEntries(rows.map((r) => [r.name, r]));
  assert.equal(byName.Drive.accepted, false, 'CC 200 does not exist: unticked, not trusted');
  assert.match(byName.Drive.notes.join(' '), /not a controller number/);
  assert.equal(byName['All Notes Off'].accepted, false, 'a channel mode message is not a parameter');
  assert.equal(byName.Resonance.page, 2);
  assert.match(byName.Resonance.notes.join(' '), /Continues the table from page 1/, 'the break is flagged');
  assert.equal(byName.Resonance.group, 'FILTER', 'the table carries on across the break');

  const { ok, profile } = candidatesToModel(rows, { label: 'Hostile' });
  assert.equal(ok, true);
  assert.deepEqual(profile.scopes.global.parameters.map((p) => p.name), ['Cutoff', 'Resonance']);
});

test('a page set in two columns is read a column at a time', async () => {
  const left = [{ x: 40, y: 40, text: 'Control Change List', size: 14 },
    ...[[1, 'Modulation'], [5, 'Glide'], [7, 'Volume'], [10, 'Pan'], [12, 'Osc Shape'], [13, 'Osc Level']]
      .map(([cc, name], i) => [{ x: 40, y: 70 + i * 14, text: String(cc) }, { x: 70, y: 70 + i * 14, text: name }, { x: 200, y: 70 + i * 14, text: '0-127' }]).flat()];
  const right = [...[[71, 'Resonance'], [74, 'Cutoff'], [73, 'Attack'], [75, 'Decay'], [72, 'Release'], [76, 'Rate']]
    .map(([cc, name], i) => [{ x: 320, y: 70 + i * 14, text: String(cc) }, { x: 350, y: 70 + i * 14, text: name }, { x: 480, y: 70 + i * 14, text: '0-127' }]).flat()];
  const manual = await readPdf(textPdf([[...left, ...right]]));
  const { rows } = findCandidates(manual.pages);
  assert.deepEqual(rows.map((r) => `${r.cc} ${r.name}`), [
    '1 Modulation', '5 Glide', '7 Volume', '10 Pan', '12 Osc Shape', '13 Osc Level',
    '71 Resonance', '74 Cutoff', '73 Attack', '75 Decay', '72 Release', '76 Rate',
  ]);
});

test('a page that is only a picture is counted and left to S2, not guessed at', async () => {
  const manual = await readPdf(textPdf([[{ x: 50, y: 50, text: 'Control Change List', size: 16 }, { x: 50, y: 80, text: '74' }, { x: 90, y: 80, text: 'Cutoff' }], []]));
  assert.deepEqual(manual.imageOnlyPages, [2]);
  assert.equal(manual.pages[1].lines.length, 0);
});

test('an address table gives its names, and its addresses as candidates (S4)', () => {
  const text = [
    'Patch Parameter Address Map',
    '+------+-----------+------------------------------------+',
    '| 00 01 | 0aaa aaaa | Filter Cutoff            (0 - 127) |',
    '| 00 02 | 0aaa aaaa | Filter Resonance         (0 - 127) |',
    '| 00 03 | 0000 00aa | Filter Type                (0 - 3) |',
    '|       |           |   0: LPF, 1: HPF, 2: BPF, 3: PKG   |',
    '+------+-----------+------------------------------------+',
  ].join('\n');
  const { rows } = findCandidates(readManualText(text).pages);
  assert.deepEqual(rows.map((r) => [r.name, r.cc, r.range?.max]), [['Filter Cutoff', null, 127], ['Filter Resonance', null, 127], ['Filter Type', null, 3]]);
  assert.deepEqual(rows[2].options.map((o) => o.label), ['LPF', 'HPF', 'BPF', 'PKG']);
  assert.match(rows[0].notes.join(' '), /Address 00 01, as the table prints it: a candidate/);
  const { ok, profile, summary } = candidatesToModel(rows, { label: 'Address table' });
  assert.equal(ok, true);
  assert.deepEqual(profile.scopes.global.parameters.map((p) => p.address), ['00 01', '00 02', '00 03']);
  for (const p of profile.scopes.global.parameters) {
    assert.equal(p.wires, undefined, `${p.name}: no message: the device shows its own`);
    assert.equal(p.provenance.verifiedOnHardware, null);
  }
  assert.ok(summary.cameThrough.includes('3 SysEx addresses, as candidates'));
});

test('an address out of order is left out, the table\'s size is not a parameter, and each block counts from its own start', () => {
  const text = [
    'Parameter Address Map',
    'Patch Common',
    '| 00 00 | 0aaa aaaa | Level          (0 - 127) |',
    '| 00 01 | 0aaa aaaa | Pan            (0 - 127) |',
    '| 00 09 | 0aaa aaaa | Portamento     (0 - 127) |',
    '| 00 03 | 0aaa aaaa | Bend Range     (0 - 24) |',
    '| 00 04 | 0aaa aaaa | Mono           (0 - 1) |',
    '| 00 07 | 0aaa aaaa | Tempo          (0 - 127) |',
    '| 00 00 00 06 | Total Size |',
    'Tone 1',
    '| 00 00 | 0aaa aaaa | Tone Level     (0 - 127) |',
    '| 00 01 | 0aaa aaaa | Tone Pan       (0 - 127) |',
  ].join('\n');
  const { rows } = findCandidates(readManualText(text).pages);
  const by = Object.fromEntries(rows.map((r) => [r.name, r]));
  assert.equal(rows.some((r) => /total size/i.test(r.name)), false, 'a size, not a parameter');
  assert.deepEqual(by.Level.address.bytes, [0, 0]);
  assert.equal(by.Portamento.address, undefined, 'out of order, and a text layer is not second-guessed');
  assert.match(by.Portamento.notes.join(' '), /out of order.*\u201c00 09\u201d was left out/);
  assert.deepEqual(by['Bend Range'].address.bytes, [0, 3], 'the row below a misprint is not condemned with it');
  assert.equal(by.Tempo.address, undefined, 'past the six bytes the block declares');
  assert.match(by.Tempo.notes.join(' '), /declares 6 bytes/);
  assert.deepEqual(by['Tone Level'].address.bytes, [0, 0], 'a new block starts again');
});

test('an address read off a picture: look-alikes put back, one misread digit settled by its column, never guessed', () => {
  const page = (cells) => ({ number: 1, width: 600, height: 800, scanned: true, imageOnly: true, lines: cells.map((texts, i) => ({
    line: i + 1, text: texts.join('  '), size: 10, bbox: [10, 20 * i, 500, 20 * i + 12],
    cells: texts.map((t, j) => ({ text: t, x0: 10 + j * 150, x1: 10 + j * 150 + 100 })),
  })) });
  const { rows } = findCandidates([page([
    ['Tone Address Map'],
    ['O0 0l', '0aaa aaaa', 'Cutoff (0 - 127)'],
    ['00 02', '0aaa aaaa', 'Resonance (0 - 127)'],
    ['00 0B', '0aaa aaaa', 'Drive (0 - 127)'],
    ['00 09', '0aaa aaaa', 'Attack (0 - 127)'],
    ['00 0A', '0aaa aaaa', 'Decay (0 - 127)'],
    ['00 0D', '0aaa aaaa', 'Sustain (0 - 127)'],
    ['00 0C', '0aaa aaaa', 'Release (0 - 127)'],
  ])]);
  const by = Object.fromEntries(rows.map((r) => [r.name, r]));
  assert.deepEqual(by.Cutoff.address.bytes, [0, 1]);
  assert.match(by.Cutoff.notes.join(' '), /read \u201cO0 0l\u201d: O as 0, l as 1/);
  // 0B between 02 and 09 does not fit; 08, an 8 for a B, is the one swap that does.
  assert.deepEqual(by.Drive.address.bytes, [0, 8]);
  assert.match(by.Drive.notes.join(' '), /only reading that fits/);
  // 0D before 0C fits neither way round with one swap that is the only one: left out.
  const kept = [by.Sustain, by.Release].filter((r) => r.address);
  assert.equal(kept.length, 1);
  assert.match([by.Sustain, by.Release].find((r) => !r.address).notes.join(' '), /out of order/);
});

test('a plain-text transcription: tab or space separated, CC numbers marked or under a CC heading', () => {
  const text = [
    'CONTROL CHANGE',
    '74\tCutoff\t0-127',
    'CC#71  Resonance',
    '',
    'Some prose about the synth, which mentions 12 things and is not a row.',
    'NRPN',
    '12  Filter Drive  0-127',
  ].join('\n');
  const { rows } = findCandidates(readManualText(text).pages);
  assert.deepEqual(rows.map((r) => [r.name, r.cc]), [['Cutoff', 74], ['Resonance', 71], ['Filter Drive', null]]);
});

test('a CC header the recogniser mangled ("CCi#", "CCit", "ccC#") still names its column', () => {
  for (const header of ['CCi#', 'CCl#', 'CC|#', 'CCit', 'CCH', 'ccC#', 'CC#']) {
    const text = ['Control Change List', `${header}    Parameter    Range`, '5    Glide Time    0-127', '7    Volume    0-127'].join('\n');
    const { rows } = findCandidates(readManualText(text).pages);
    assert.deepEqual(rows.map((r) => [r.name, r.cc]), [['Glide Time', 5], ['Volume', 7]], header);
  }
});

test('under a CC chart\'s title, an unread header cell over the numbers is the CC column; elsewhere it is not', () => {
  const chart = (title, header) => [title, `${header}    Parameter    Range`, '100    Tune    0-127', '101    Pitch    0-127'].join('\n');
  for (const header of ['C0#', 'ccC', 'Cc&']) {
    const { rows } = findCandidates(readManualText(chart('Control Change List', header)).pages);
    assert.deepEqual(rows.map((r) => [r.name, r.cc]), [['Tune', 100], ['Pitch', 101]], header);
  }
  // A patch list's "No." column is not a controller.
  const { rows } = findCandidates(readManualText(['Preset List', 'No.    Name    Category', '1    Brass    Brass', '2    Strings    Pad'].join('\n')).pages);
  assert.ok(rows.every((r) => r.cc == null), JSON.stringify(rows.map((r) => [r.name, r.cc])));
});

test('no imported parameter is ever emitted as verified', async () => {
  const manual = await readPdf(textPdf([[{ x: 50, y: 30, text: 'Control Change List', size: 16 }, ...chartRuns([{ cc: 74, name: 'Cutoff', range: '0-127' }, { cc: 64, name: 'Sustain', options: [{ value: 0, label: 'Off' }, { value: 64, label: 'On' }] }])]]));
  const bytes = new Uint8Array([1, 2, 3]);
  const sha256 = await sha256Hex(bytes);
  assert.equal(sha256, '039058c6f2c0cb492c533b0a4d14ef77cc0f78abccced5287d84a1a2011cfb81');
  const { ok, profile, errors } = candidatesToModel(findCandidates(manual.pages).rows, { label: 'Test', file: 'test.pdf', sha256 });
  assert.equal(ok, true, errors.join('; '));
  assert.equal(profile.completeness, 'structural-only');
  assert.equal(profile.provenance.source, 'imported');
  assert.equal(profile.provenance.verifiedOnHardware, null);
  assert.deepEqual(profile.sources, [{ type: 'manual', file: 'test.pdf', sha256, notes: profile.sources[0].notes }]);
  for (const p of profile.scopes.global.parameters) {
    assert.equal(p.provenance.verifiedOnHardware, null);
    assert.equal(p.provenance.verifiedRoundTrip, false);
    assert.equal(p.provenance.verifiedFullDump, false);
    assert.equal(p.provenance.confirmations, 0);
    assert.equal(p.provenance.importedFrom, 'manual');
    assert.equal(p.source.doc, 0);
    assert.ok(p.source.page >= 1 && p.source.line >= 1, `${p.name} cites its page and line`);
  }
  const sustain = profile.scopes.global.parameters.find((p) => p.name === 'Sustain');
  assert.equal(sustain.valueType, 'enum');
  assert.deepEqual(sustain.enum, [{ id: 'off', label: 'Off', wire: 0 }, { id: 'on', label: 'On', wire: 64 }]);
  assert.deepEqual(sustain.wires, [{ dir: 'write', msg: 'cc', cc: 64 }]);
});

test('a model from a manual resolves and saves the way the designer saves one', () => {
  const { rows } = findCandidates(readManualText('CONTROL CHANGE\n74  Cutoff  0-127\n9  Osc Type  0: Saw, 1: Square\n\nNRPN\nDrive  0-127\n').pages);
  const { ok, profile } = candidatesToModel(rows, { label: 'Saved' });
  assert.equal(ok, true);
  const merged = resolveModel(profile, {});
  const resolved = resolveParams(merged);
  assert.deepEqual(resolved.map((p) => p.name), ['Cutoff', 'Osc Type', 'Drive']);
  assert.deepEqual([resolved[0].wires.write.msg, resolved[0].wires.write.cc], ['cc', 74]);
  assert.deepEqual(resolved[2].wires, {}, 'a name with no CC sends nothing until the hardware gives it a message');
  const legacy = buildLegacyProfile(merged, { legacyId: 'user.saved', embedDpdModel: profile });
  assert.ok(Array.isArray(legacy.parameters) && legacy.parameters.length === 3);
});

test('adding to a profile already open: names it has are kept, the manual joins its sources', () => {
  const open = {
    schemaVersion: 1, id: 'user.test', version: '1.0.0', kind: 'model', label: 'Open',
    sources: [{ type: 'webpage', title: 'Somebody\'s notes' }],
    scopes: { global: { kind: 'global', label: 'Parameters', instances: 1, parameters: [{ id: 'cutoff', name: 'Cutoff', valueType: 'continuous' }] } },
  };
  const before = JSON.stringify(open);
  const { rows } = findCandidates(readManualText('CONTROL CHANGE\n74  Cutoff  0-127\n71  Resonance  0-127\n').pages);
  const { ok, model, added, skipped } = addCandidatesToModel(open, rows, { file: 'manual.pdf' });
  assert.equal(ok, true);
  assert.equal(JSON.stringify(open), before, 'the open model is not changed in place');
  assert.deepEqual([added, skipped], [1, 1]);
  assert.equal(model.sources.length, 2);
  const resonance = model.scopes.global.parameters.find((p) => p.name === 'Resonance');
  assert.equal(resonance.source.doc, 1, 'cites the manual, not the first source');
});

// --- The answer key --------------------------------------------------------------------------------

/** The 7-bit CC parameters of a profile in the repository, as a chart would print them. */
function chartOf(profile) {
  const recipes = new Map((profile.messageRecipes ?? []).map((r) => [r.id, r]));
  const latin1 = (s) => /^[\x20-\x7e\xa0-\xff]*$/.test(s);
  const rows = [];
  for (const p of profile.parameters ?? []) {
    const recipe = recipes.get(p.messageRecipe);
    if (recipe?.kind !== 'cc' || !Number.isInteger(recipe.controller) || recipe.controller > 119) continue;
    if (!latin1(p.name) || !latin1(p.group ?? '')) continue;
    const range = p.range && p.range.max <= 127 ? p.range : null;
    if (!range && !p.choices) continue;
    const options = (p.choices ?? []).map((c) => ({ value: c.value, label: c.label }));
    if (!options.every((o) => latin1(o.label))) continue;
    // A name too long for its column would run into the range printed beside it; a real chart wraps it.
    const wide = [...p.name].reduce((w, ch) => w + (/[A-Z0-9 ]/.test(ch) ? 7.2 : 5.6), 0);
    if (COLUMNS.cc + 40 + wide > COLUMNS.range - 10) continue;
    // And an option too long for the page would run off its edge.
    if (options.some((o) => COLUMNS.values + 6 * `${o.value}: ${o.label}`.length > 590)) continue;
    // And a list of options longer than a page would carry on over the page break, off its row.
    if (options.length > 40) continue;
    rows.push({ group: p.group ?? '', name: p.name, cc: recipe.controller, range, options });
  }
  return rows;
}

function chartPdf(rows) {
  const pages = [];
  let current = [];
  let y = 60;
  let group = null;
  const flush = () => { pages.push(current); current = []; y = 50; };
  current.push({ x: 50, y: 30, text: 'Control Change List', size: 16 });
  current.push({ x: COLUMNS.cc, y: 45, text: 'CC#' }, { x: COLUMNS.name, y: 45, text: 'Parameter' }, { x: COLUMNS.range, y: 45, text: 'Range' }, { x: COLUMNS.values, y: 45, text: 'Values' });
  for (const row of rows) {
    const height = 13 * Math.max(1, row.options.length) + (row.group !== group ? 22 : 0);
    if (y + height > 800) flush();
    if (row.group !== group) {
      group = row.group;
      y += 6;
      current.push({ x: COLUMNS.cc, y, text: group, size: 12 });
      y += 16;
    }
    current.push({ x: COLUMNS.cc, y, text: String(row.cc) }, { x: COLUMNS.name, y, text: row.name });
    if (row.range) current.push({ x: COLUMNS.range, y, text: `${row.range.min}-${row.range.max}` });
    row.options.forEach((o, i) => current.push({ x: COLUMNS.values, y: y + i * 13, text: `${o.value}: ${o.label}` }));
    y += 13 * Math.max(1, row.options.length);
  }
  flush();
  return textPdf(pages);
}

test('the answer key: charts printed from the repository\'s CC profiles read back as they were printed', async (t) => {
  const files = readdirSync(PROFILES).filter((f) => f.endsWith('.ceditor-device.json')).sort();
  let printed = 0;
  let found = 0;
  const wrong = [];
  const missed = [];
  let charts = 0;
  let flagged = 0;
  for (const file of files) {
    const rows = chartOf(JSON.parse(readFileSync(path.join(PROFILES, file), 'utf8')));
    if (rows.length < 4) continue;
    charts += 1;
    const manual = await readPdf(chartPdf(rows));
    const read = findCandidates(manual.pages).rows;
    printed += rows.length;
    // Matched in order: a chart's rows are read in the order they were printed.
    let at = 0;
    for (const expected of rows) {
      const index = read.findIndex((r, i) => i >= at && r.name === expected.name && r.cc === expected.cc);
      if (index < 0) { missed.push(`${file}: ${expected.cc} ${expected.name}`); continue; }
      at = index + 1;
      found += 1;
      const got = read[index];
      const problems = [];
      // A heading such as "MIDI CC" names the chart, so it is the rows' table, not their group.
      const title = /midi\s*cc|control\s*change/i.test(expected.group);
      if (title ? got.table !== expected.group : got.group !== expected.group) problems.push(`group ${JSON.stringify(got.group)}`);
      if (expected.range && JSON.stringify(got.range) !== JSON.stringify({ min: expected.range.min, max: expected.range.max })) problems.push(`range ${JSON.stringify(got.range)}`);
      const want = expected.options.map((o) => `${o.value}:${o.label}`).join('|');
      const have = (got.options ?? []).map((o) => `${o.wire}:${o.label}`).join('|');
      if (want !== have) problems.push(`options ${have} for ${want}`);
      // Never silently wrong: a row the reader doubts says so, and a person checks it.
      if (problems.length && got.notes.length) flagged += 1;
      else if (problems.length) wrong.push(`${file}: ${expected.cc} ${expected.name}: ${problems.join(', ')}`);
    }
    // And nothing read that was not printed.
    const extra = read.filter((r) => !rows.some((e) => e.name === r.name && e.cc === r.cc));
    for (const r of extra) wrong.push(`${file}: read ${r.cc} ${JSON.stringify(r.name)}, which the chart does not print`);
  }
  t.diagnostic(`${charts} charts, ${printed} rows printed, ${found} found, ${flagged} read differently and flagged, ${wrong.length} wrong`);
  assert.ok(charts >= 50, `charts printed from ${charts} profiles`);
  assert.deepEqual(wrong.slice(0, 20), [], `${wrong.length} rows read wrongly`);
  // A name the reader cannot take as a name (a sentence, a header word) is missed, never misread.
  if (process.env.SHOW_MISSED) t.diagnostic(missed.join("\n"));
  assert.ok(flagged <= printed * 0.01, `${flagged} of ${printed} rows read differently and flagged`);
  assert.ok(found / printed >= 0.98, `${found} of ${printed} rows found; first missed: ${missed.slice(0, 10).join('; ')}`);
});

// --- The address answer key (S4) -----------------------------------------------------------------------

const bytesOf = (hex) => hex.trim().split(/\s+/).map((b) => parseInt(b, 16));
const seven = (bytes) => bytes.reduce((n, b) => n * 128 + b, 0);
const unseven = (n, length) => Array.from({ length }, (_, i) => Math.floor(n / 128 ** (length - 1 - i)) % 128);
const hexOf = (bytes) => bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');

/**
 * A Roland profile's parameters as its manual prints them: a table a block, headed by the block's name,
 * each row the offset from the block's start, its bit pattern and its name, the block's size last.
 */
function addressTables(profile) {
  const blocks = new Map();
  for (const p of profile.parameters ?? []) {
    if (!p.address || !p.group || !/^[\x20-\x7e]+$/.test(p.name) || p.name.length > 30) continue;
    const list = blocks.get(p.group) ?? [];
    list.push({ name: p.name, value: seven(bytesOf(p.address)), size: p.length ?? p.size ?? 1, range: p.range });
    blocks.set(p.group, list);
  }
  const lines = ['Parameter Address Map'];
  const expected = [];
  for (const [group, list] of blocks) {
    list.sort((a, b) => a.value - b.value);
    const base = list[0].value;
    const names = new Set();
    const rows = list.filter((p) => !names.has(p.name) && names.add(p.name)).slice(0, 40);
    const width = rows.at(-1).value - base > 127 * 128 ? 3 : 2;
    lines.push('', group.toUpperCase(), '+------+-----------+------------------------------------+');
    for (const p of rows) {
      const offset = unseven(p.value - base, width);
      const range = p.range && Number.isFinite(p.range.min) ? `(${p.range.min} - ${p.range.max})` : '';
      lines.push(`| ${hexOf(offset)} | 0aaa aaaa | ${p.name.padEnd(30)} ${range} |`);
      expected.push({ group: group.toUpperCase(), name: p.name, address: hexOf(offset) });
    }
    const last = rows.at(-1);
    lines.push(`| ${hexOf(unseven(last.value - base + last.size, 4))} | Total Size |`);
  }
  return { text: lines.join('\n'), expected };
}

test('the address answer key: the Roland profiles\' address maps, printed as their manuals print them, read back', (t) => {
  const files = readdirSync(PROFILES).filter((f) => /^roland-.*\.ceditor-device\.json$/.test(f)).sort().filter((_, i) => i % 4 === 0);
  let printed = 0;
  let exact = 0;
  const wrong = [];
  for (const file of files) {
    const profile = JSON.parse(readFileSync(path.join(PROFILES, file), 'utf8'));
    const { text, expected } = addressTables(profile);
    if (!expected.length) continue;
    const { rows } = findCandidates(readManualText(text).pages);
    // In the order printed: a block's heading is not always read as one (seven words, a "·"), and the
    // same name is printed in every part's block.
    let at = 0;
    for (const want of expected) {
      printed += 1;
      const found = rows.findIndex((r, i) => i >= at && r.name === want.name);
      if (found < 0) continue;
      at = found + 1;
      const row = rows[found];
      if (!row?.address) continue;
      const got = hexOf(row.address.bytes);
      if (got === want.address) exact += 1;
      else wrong.push(`${file} ${want.group} ${want.name}: ${got} for ${want.address}`);
    }
    // Every row the reader made from these tables is one of the profile's: a size line is no parameter.
    assert.equal(rows.filter((r) => /total size/i.test(r.name)).length, 0, file);
  }
  t.diagnostic(`${files.length} manuals, ${printed} addresses printed, ${exact} read exactly, ${wrong.length} wrong`);
  assert.ok(printed > 500, `${printed} addresses printed`);
  assert.deepEqual(wrong.slice(0, 10), [], `${wrong.length} addresses wrong`);
  assert.ok(exact / printed >= 0.97, `${exact} of ${printed}`);
});
