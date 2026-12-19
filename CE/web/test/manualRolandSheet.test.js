// The manual importer on the MIDI sheets of Roland's first SysEx synths, which are to be had only as
// scans: parameter tables numbered by a plain offset, with where each block starts in a table of its own
// (utils/offsetTables.js), messages set out a byte a row in binary (utils/byteTables.js), and two columns
// to a page (utils/manualScan.js). The sheet here is made up, laid out as those are; the manuals
// themselves are Roland's and not in this repository.
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { countOffsets, offsetCandidates } from '../src/CE_Application/utils/offsetTables.js';
import { byteTables } from '../src/CE_Application/utils/byteTables.js';
import { candidatesToModel, findCandidates } from '../src/CE_Application/utils/manualImport.js';
import { readMessageFormat } from '../src/CE_Application/utils/manualFormat.js';
import { readScannedPage, scanNotes, tesseractEngine } from '../src/CE_Application/utils/manualScan.js';
import { drawColumns, localOcrWorker, spoil } from './support/scanFixture.js';

/** A scanned page of these lines, each a string with its cells apart by " | ". */
const page = (lines, number = 1) => ({
  number, scanned: true, width: 2000, height: 3000,
  lines: lines.map((l, i) => ({
    line: i + 1, page: number, text: l.replaceAll(' | ', ' '), bbox: [100, 100 + i * 30, 900, 125 + i * 30],
    cells: l.split(' | ').map((text, k) => ({ text, x: 100 + k * 200, x1: 280 + k * 200 })),
  })),
});

const PART = [
  ['Pitch Coarse', '0 - 72', '(C1,C#1 - C7)'], ['Pitch Fine', '0 - 100', '(-50 - +50)'], ['Wave Form', '0 - 1', '(SQU,SAW)'],
  ['Pulse Width', '0 - 100', ''], ['Cutoff Frequency', '0 - 100', ''], ['Resonance', '0 - 30', ''],
  ['Envelope Depth', '0 - 100', ''], ['Attack Time', '0 - 100', ''], ['Decay Time', '0 - 100', ''], ['Level', '0 - 100', ''],
];
const tableLines = (rows = PART.map(([name, range, shown], i) => [i, name, range, shown])) => [
  '*4-2 Each part block consists of the following.', 'Offset | Function | Value',
  ...rows.map((r) => r.filter((c) => c !== '').join(' | ')),
];
const MAP = [
  'Address | Description',
  '[ 00 - 00 - 00 ] | Upper Part | temp. area | *4-1, 4-2', '[ 00 - 00 - 40 ] | Lower Part | temp. area | *4-1, 4-2',
];

test('offsets: the count settles what was not read, and drops what breaks it', () => {
  assert.deepEqual(countOffsets([0, 1, null, 3, 4]), [0, 1, 2, 3, 4], 'an unread one is known from those round it');
  assert.deepEqual(countOffsets([0, 1, 12, 3, 4]), [0, 1, 2, 3, 4], 'a misread one is put right');
  assert.deepEqual(countOffsets([0, 1, 2, 4, 5]), [0, 1, 2, 4, 5], 'a row the reading missed leaves its gap');
  assert.deepEqual(countOffsets([0, 1, null, 4, 5]), [0, 1, null, 4, 5], 'at a gap nothing says which it is');
  assert.deepEqual(countOffsets([null, null, null]), [null, null, null]);
});

test('an offset table: each row at every block that has its layout', () => {
  const { rows } = offsetCandidates([page([...tableLines(), ...MAP])]);
  assert.deepEqual(rows.map((r) => r.name), PART.map(([name]) => name));
  assert.deepEqual(rows.map((r) => r.address.bytes.at(-1)), PART.map((_, i) => i));
  assert.deepEqual(rows[0].places.map((p) => [p.name, p.base]), [['Upper Part', '00 00 00'], ['Lower Part', '00 00 40']]);
  const out = candidatesToModel(rows.map((r) => ({ ...r, accepted: true })), { label: 'Synth', file: 'sheet.pdf', pictures: [1] });
  assert.ok(out.ok, out.errors?.join('; '));
  assert.deepEqual(Object.values(out.profile.scopes).map((s) => [s.base, s.parameters.length]), [['00 00 00', 10], ['00 00 40', 10]]);
});

test('an offset table: a value its labels contradict is not ticked', () => {
  const lines = tableLines();
  lines[3] = '1 | Pitch Fine | 0 - 160 | (-50 - +50)';
  const { rows } = offsetCandidates([page([...lines, ...MAP])]);
  const fine = rows.find((r) => r.name === 'Pitch Fine');
  assert.ok(!fine.accepted || fine.range.max === 100, 'left out, or put right by what is shown beside it');
  if (!fine.accepted) assert.ok(fine.notes.length);
});

const BYTES = (command, code, rest) => [
  'a | 1111 0000 | Exclusive status', 'b | 0100 0001 | Roland ID #', 'c | 0000 nnnn | Device-ID # = MIDI basic channel',
  'where nnnn + 1 = channel #', 'd | 0001 0110 | Model-ID # | (X-5)', `e | ${command} | Command-ID # | (${code})`, ...rest, 'z | 1111 0111 | End of System Exclusive',
];
const ADDRESS = ['f | 0aaa aaaa | Address MSB', 'g | 0bbb bbbb | Address', 'h | 0ccc cccc | Address LSB'];
const REQUEST = ['6.1 Request data (One way) | RQ1 11H', 'Byte | Description', ...BYTES('0001 0001', 'RQ1', [...ADDRESS, 'i | 0ddd dddd | Size MSB', 'j | 0eee eeee | Size', 'k | 0fff ffff | Size LSB', 'l | 0ggg gggg | Checksum'])];
const SET = ['6.2 Data set (One way) | DT1 12H', 'Byte | Description', ...BYTES('0001 0010', 'DT1', [...ADDRESS, 'i | 0ddd dddd | Data', 'j | 0eee eeee | Checksum'])];
const DT1 = 'F0 41 $deviceId $modelId 12 $address $encodedValue $checksum F7';
const RQ1 = 'F0 41 $deviceId $modelId 11 $address $size $checksum F7';
const templates = (format) => format.shapes.map((s) => s.template.join(' ')).sort();

test('byte tables: the messages, with the model ID both carry', () => {
  const format = readMessageFormat([page([...REQUEST, ...SET])]);
  assert.deepEqual(format.modelId.bytes, [0x16]);
  assert.equal(format.addressBytes, 3);
  assert.deepEqual(format.shapes.map((s) => s.id).sort(), ['dt1', 'rq1']);
  assert.deepEqual(templates(format), [RQ1, DT1].sort());
});

test('byte tables: binary the picture lost is known by its words, and by the other messages', () => {
  const lost = (lines) => lines.map((l) => l.replace('1111 0000', '?').replace('0100 0001', '0100 000}').replace('1111 0111', '111) 0)').replace('Exclusive status', 'Exclusive stolus'));
  const set = lost(SET).map((l) => l.replace('0001 0010', '?').replace('0001 0110', '?'));
  const { messages } = byteTables([page([...lost(REQUEST), ...set, ...lost(REQUEST)])]);
  assert.deepEqual(messages.map((m) => m.commandName), ['Request data 1 RQ1', 'Data set 1 DT1', 'Request data 1 RQ1']);
  for (const m of messages) assert.equal(m.tokens[3].value, 0x16);
});

test('byte tables: a message short of a byte, or whose command nothing confirms, is left out', () => {
  const short = SET.filter((l) => !l.includes('| Address LSB'));
  const unknown = SET.map((l) => l.replace('0001 0010', '?').replace('(DT1)', '(XXQ)').replace('DT1 12H', '???'));
  const { messages, taken } = byteTables([page([...REQUEST, ...SET, ...short, ...unknown])]);
  assert.equal(messages.length, 2);
  assert.equal(taken.size > 30, true, 'where they are is known, so nothing else reads them');
  // Two that disagree about the model say nothing of it.
  assert.equal(byteTables([page([...REQUEST, ...SET.map((l) => l.replace('0001 0110', '0001 0100'))])]).messages.length, 0);
});

test('byte tables: a worked example proves the checksum, and one with a digit misread does not count', () => {
  const example = (size, sum) => ['To request it, send the following. RQ1', 'a | F0h | Exclusive status', 'b | 4lh | Roland ID#', 'c | 00h | Device-ID#', 'd | 16h | Model-ID#', 'e | 11h | Command-ID# (RQ1)',
    'f | 00h | Address MSB', 'g | 00h | Address', 'h | 00h | Address LSB', 'i | 00h | Size MSB', `j | ${size} | Size`, 'k | 40h | Size LSB', `l | ${sum} | Check sum`, 'm | F7h | End of System Exclusive'];
  const words = ['The checksum provides a bit pattern where the least significant 7 bits are zero when', 'values for an address, size, and that checksum are summed.'];
  const pages = [page([...words, ...REQUEST, ...SET, ...example('03h', '3Dh'), ...example('08h', '3Dh')])];
  const format = readMessageFormat(pages);
  assert.equal(format.checksum.id, 'roland-7bit');
  assert.equal(format.checksum.proof, 'example');
  assert.equal(format.checksum.examples.length, 1);
});

// --- As a picture -------------------------------------------------------------------------------------

let ocr = null;
before(async () => { const { worker, PSM } = await localOcrWorker(); ocr = { worker, engine: tesseractEngine(worker, PSM) }; });
after(async () => { await ocr?.worker.terminate(); });

test('a scanned sheet in two columns: the table, the block starts and the messages', { timeout: 240000 }, async (t) => {
  const cells = (l) => l.split(' | ');
  const left = [...tableLines().map(cells), '', ...MAP.map(cells)].map((l) => (l.length === 4 && /temp/.test(l[2]) ? [l[0], '', `${l[1]}  ${l[2]}  ${l[3]}`] : l.length === 2 && /Address/.test(l[0]) ? [l[0], '', l[1]] : l));
  const right = [...REQUEST, '', ...SET].map(cells);
  const { gray } = drawColumns([
    { x: 24, stops: [0, 30, 130, 180], lines: left },
    { x: 320, stops: [0, 24, 90, 200], lines: right.map((l) => (/^\d/.test(l[0]) || /^Byte/.test(l[0]) ? [l.join('   ')] : l)) },
  ]);
  const read = await readScannedPage(spoil(gray, { rotate: 0.6, noise: 10, paper: 235 }), ocr.engine);
  const pages = [{ number: 1, scanned: true, width: read.width, height: read.height, lines: read.lines }];
  const rows = scanNotes(findCandidates(pages).rows, pages);
  const format = readMessageFormat(pages);
  t.diagnostic(`${rows.length} rows, ${rows.filter((r) => r.accepted).length} ticked; ${format.shapes.map((s) => s.id).join(', ')}`);
  let exact = 0;
  for (const row of rows) {
    const i = PART.findIndex(([name]) => name === row.name);
    const same = i >= 0 && row.address?.bytes.at(-1) === i && row.range && `${row.range.min} - ${row.range.max}` === PART[i][1];
    if (same) exact += 1;
    else assert.ok(!row.accepted || row.notes.length, `${row.name}: wrong, and the row does not say so`);
  }
  assert.ok(exact >= 8, `${exact} of ${PART.length} rows read exactly`);
  assert.deepEqual(rows.find((r) => r.places)?.places.map((p) => p.base), ['00 00 00', '00 00 40']);
  assert.deepEqual(format.modelId.bytes, [0x16]);
  assert.deepEqual(templates(format), [RQ1, DT1].sort());
});
