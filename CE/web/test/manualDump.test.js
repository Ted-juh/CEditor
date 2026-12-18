// manualDump.js reads a manual's dumps: the table that says where each value sits, the packing that
// fits eight-bit data into MIDI's seven, and each dump message the format reader found, made whole.
// The pages are written afresh in the three layouts real manuals were found to use (Waldorf's indexed
// tables, Sequential's "Param NRPN Range Description" with its packed MS bit, Korg's ASCII tables
// placing one table inside another), not copied; the device is made up. Each test then builds the
// profile the screen would, and runs the engine's own dump round trip over what it laid out.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readManualText, findCandidates, candidatesToModel, addCandidatesToModel } from '../src/CE_Application/utils/manualImport.js';
import { readMessageFormat, formatToModel } from '../src/CE_Application/utils/manualFormat.js';
import { readDumpTables, readPacking, readDumps, packedLength, readShownValue } from '../src/CE_Application/utils/manualDump.js';
import { dumpDecision, chosenPacking } from '../src/CE_Application/utils/formatDecisions.js';
import { dumpRoundTrip, parseDump } from '../src/CE_Application/generated/dpd/dumps.mjs';
import { unpack8to7 } from '../src/CE_Application/generated/dpd/codecs.mjs';

const pagesOf = (...texts) => readManualText(texts.join('\f')).pages;

/** The whole way: rows into a profile, the format added with its dumps, as the screen does it. */
function build(pages, { packOrder } = {}) {
  const { rows } = findCandidates(pages);
  const made = candidatesToModel(rows, { label: 'XR-7' });
  assert.ok(made.ok, made.errors?.join('; '));
  const format = readMessageFormat(pages);
  const out = formatToModel(made.profile, made.profile, format, { chosen: format.shapes.map((s) => s.id), packOrder });
  assert.ok(out.ok, out.errors?.join('; '));
  return { rows, format, model: out.model, framed: out.dumps };
}

const WALDORF = [
  '2.3 PDMP',
  'So the full format of a PDMP Dump is:',
  'F0h, 3Eh, 55h, DEV, 10h, BB, NN, --PDATA--, CHK, F7h',
  'Index Label Value   Description',
  '0   EXC   F0h   Marks Start of SysEx',
  '1   IDW   3Eh   Waldorf Music ID',
  '2   IDE   55h   XR-7 ID',
  '3   DEV   Device ID',
  '4   IDM   10h   here PDMP (Patch Dump)',
  '5   BB   see above   Location',
  '6   NN   see above   Location',
  '7-14 PDATA see 3.1   Patch data',
  '15   CHK   PDATA & 7Fh   Checksum',
  '16   EOX   F7h   End of SysEx',
  '2.4 PREQ',
  'F0h, 3Eh, 55h, DEV, 00h, BB, NN, F7h',
  'Index Label Value   Description',
  '0   EXC   F0h   Marks Start of SysEx',
  '1   IDW   3Eh   Waldorf Music ID',
  '2   IDE   55h   XR-7 ID',
  '3   DEV   Device ID',
  '4   IDM   00h   here PREQ (Patch request)',
  '5   BB   see above   Location',
  '6   NN   see above   Location',
  '7   EOX   F7h   End of SysEx',
].join('\n');

const WALDORF_DATA = [
  '3.1 PDATA - Patch Data',
  'Index   Range    Value        Parameter',
  '0       0..127   0..127       Filter Cutoff',
  '1       0..127   -64..+63     Osc Detune',
  '2       0..1     off,on       Osc Sync',
  '3       reserved',
  '4       0..3     see 4.1      Osc Wave',
  '5       0..127   -200%..+196%  Filter Keytrack',
  '6       32..127  ASCII        Name Char',
  '7       32..127  ASCII        Name Char',
  '4.1 Waves',
  'Index   Name',
  '0       Saw',
  '1       Square',
  '2       Triangle',
  '3       Noise',
].join('\n');

test('Waldorf: the indexed table of the data a dump holds, and the dump framed from its diagram', () => {
  const pages = pagesOf(WALDORF, WALDORF_DATA);
  const tables = readDumpTables(pages);
  // The message diagrams are the format reader's, and a list of names is a list, not a dump's table.
  assert.deepEqual(tables.map((t) => t.title), ['3.1 PDATA - Patch Data']);
  const rows = tables[0].rows;
  assert.deepEqual(rows.map((r) => [r.offset, r.name]), [[0, 'Filter Cutoff'], [1, 'Osc Detune'], [2, 'Osc Sync'], [4, 'Osc Wave'], [5, 'Filter Keytrack']]);
  assert.deepEqual(rows[1].shown, { min: -64, max: 63 });
  assert.deepEqual(rows[2].options.map((o) => o.label), ['off', 'on']);
  // "see 4.1": the values named from the list, one for each value sent.
  assert.deepEqual(rows[3].options.map((o) => `${o.wire} ${o.label}`), ['0 Saw', '1 Square', '2 Triangle', '3 Noise']);
  assert.deepEqual(rows[4].shown, { min: -200, max: 196, unit: '%' });
  assert.deepEqual(tables[0].text, { from: 6, to: 7 });

  const format = readMessageFormat(pages);
  const [dump] = readDumps(pages, format);
  assert.equal(dump.table.title, '3.1 PDATA - Patch Data');
  assert.equal(dump.request, 'preq');
  assert.deepEqual(dump.payload, { offset: 7, size: 8 });
  assert.equal(dump.packed, false);
  assert.deepEqual(dump.checksum, { type: 'sum-7bit', fromOffset: 7, toOffset: 14, byteOffset: 15 });
  assert.deepEqual(dump.prefix, ['F0', '3E', '55', '$deviceId', '10']);
  assert.match(dump.notes.join(' '), /Bytes 6 to 7 are the name/);

  const { model, framed } = build(pages);
  assert.equal(framed, 1);
  const made = model.dumps.find((d) => d.message);
  assert.equal(made.requestShape, 'preq');
  assert.deepEqual(made.layout.map((e) => e.offset), [0, 1, 2, 4, 5]);
  assert.equal(made.provenance.importedFrom, 'manual');
  assert.deepEqual(dumpRoundTrip(made, model).failures, []);
});

const SEQUENTIAL = [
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
].join('\n');

const SEQUENTIAL_DATA = [
  'Program Parameter Data',
  'The parameter numbers in the program dumps differ from the NRPN numbers.',
  'Param  NRPN     Range    Description',
  '0      0        0 - 120  Osc Frequency, in semitones',
  '1      5        0 - 254  Mod Amount; -127 to +127',
  '2      9        0 - 2    Glide Mode:',
  '                         0 Off',
  '                         1 Fixed',
  '                         2 Scaled',
  '3 - 6  20 - 23  0 - 127  Seq Track, steps 1-4',
  '7      30       0 - 127  Level',
  'Packed Data Format',
  'Data is packed in 8 byte "packets", with the MS bit stripped from 7 parameter',
  'bytes, and packed into an eighth byte, sent at the start of the packet.',
  'Input Data              Packed MIDI data',
  '1 A7 A6 A5 A4 A3 A2 A1 A0   1   00 G7 F7 E7 D7 C7 B7 A7',
  '2 B7 B6 B5 B4 B3 B2 B1 B0   2   00 A6 A5 A4 A3 A2 A1 A0',
].join('\n');

test('Sequential: Param and NRPN columns, a run of bytes in one row, packed seven in eight', () => {
  const pages = pagesOf(SEQUENTIAL, SEQUENTIAL_DATA);
  const [table] = readDumpTables(pages);
  assert.equal(table.title, 'Program Parameter Data');
  assert.deepEqual(table.rows.map((r) => [r.offset, r.nrpn, r.name]), [
    [0, 0, 'Osc Frequency'], [1, 5, 'Mod Amount'], [2, 9, 'Glide Mode'],
    [3, 20, 'Seq Track Step 1'], [4, 21, 'Seq Track Step 2'], [5, 22, 'Seq Track Step 3'], [6, 23, 'Seq Track Step 4'],
    [7, 30, 'Level'],
  ]);
  assert.deepEqual(table.rows[1].shown, { min: -127, max: 127 });
  assert.deepEqual(table.rows[2].options.map((o) => o.label), ['Off', 'Fixed', 'Scaled']);

  const packing = readPacking(pages);
  assert.equal(packing.order, 'msb-low-first');
  assert.equal(packedLength(16), 19);
  assert.deepEqual(packing.counts.map((c) => [c.unpacked, c.packed, c.fits]), [[16, 19, true]]);

  const { rows, format, model } = build(pages);
  // The NRPN beside each value is the message that sets it live.
  const mod = Object.values(model.scopes).flatMap((s) => s.parameters).find((p) => p.name === 'Mod Amount');
  assert.deepEqual(mod.wires, [{ dir: 'write', msg: 'nrpn', nrpn: '00 05' }]);
  assert.equal(mod.access.write, true);
  const dump = model.dumps.find((d) => d.message);
  assert.equal(dump.requestShape, 'request-program-transmit');
  assert.deepEqual(dump.message.payload, { offset: 6, size: 16, pack: { type: 'packed8to7', packOrder: 'msb-low-first', groupSize: 7 } });
  assert.equal(dump.message.completion.bytes, 6 + 19 + 1);
  // A value over 127 in eight-bit data is a byte of eight bits.
  assert.deepEqual(dump.layout.find((e) => e.offset === 1).codec, { type: 'u8' });
  assert.deepEqual(dumpRoundTrip(dump, model).failures, []);

  // A dump as the synth would send it, packed by hand the manual's way: the value 200 at byte 1
  // has its top bit in the eighth byte's lowest but one.
  const data = [60, 200, 1, 10, 11, 12, 13, 99, 0, 0, 0, 0, 0, 0, 0, 0];
  const wire = [];
  for (let g = 0; g < data.length; g += 7) {
    const group = data.slice(g, g + 7);
    wire.push(group.reduce((m, b, i) => m | (((b >> 7) & 1) << i), 0), ...group.map((b) => b & 0x7f));
  }
  assert.deepEqual(unpack8to7(wire, 'msb-low-first', 7).slice(0, 16), data);
  const message = [0xf0, 0x01, 0x2a, 0x02, 0x00, 0x05, ...wire, 0xf7];
  const read = parseDump(dump, message, model);
  assert.ok(read.ok);
  const values = read.valuesById;
  const id = (name) => `global.${Object.values(model.scopes).flatMap((s) => s.parameters).find((p) => p.name === name).id}`;
  assert.equal(values[id('Mod Amount')], 200);
  assert.equal(values[id('Level')], 99);

  // The decision: proved by the count; not packed contradicts it, and is what Add then writes.
  const decision = dumpDecision(format, { rows });
  assert.equal(decision.chosen, 'msb-low-first');
  assert.equal(decision.verdict, 'proved');
  const none = dumpDecision(format, { rows, choice: 'none' });
  assert.equal(none.verdict, 'contradicted');
  assert.equal(chosenPacking(none), null);
  assert.equal(dumpDecision(format, { rows, choice: 'msb-high-first' }).verdict, 'contradicted');
  const plain = build(pages, { packOrder: null }).model.dumps.find((d) => d.message);
  assert.equal(plain.message.payload.pack, undefined);
});

const KORG = [
  '(1) CURRENT PROGRAM DATA DUMP REQUEST                              R',
  '+----------------+--------------------------------------------------+',
  '| F0,42,3g,77    | EXCLUSIVE HEADER                                 |',
  '| 0001 0000 (10) | CURRENT PROGRAM DATA DUMP REQUEST      10H       |',
  '| 1111 0111 (F7) | EOX                                              |',
  '+----------------+--------------------------------------------------+',
  '(2) CURRENT PROGRAM DATA DUMP                                    R/T',
  '+----------------+--------------------------------------------------+',
  '| F0,42,3g,77    | EXCLUSIVE HEADER                                 |',
  '| 0100 0000 (40) | CURRENT PROGRAM DATA DUMP              40H       |',
  '| 0ddd dddd (dd) | Data                                  (NOTE 1,2) |',
  '|     :          |  :                                               |',
  '| 1111 0111 (F7) | EOX                                              |',
  '+----------------+--------------------------------------------------+',
  '',
  ' NOTE 1: CURRENT PROGRAM DATA DUMP FORMAT',
  '         20Bytes = 7*2+6 -> 8*2+(1+6) => 23Bytes',
  '         (TABLE 1)',
  '',
  ' NOTE 2: The dump data conversion',
  '   DATA ( 1set = 8bit x 7Byte )',
  '    MIDI DATA ( 1set = 7bit x 8Byte )',
  '   7n+6,5,4,3,2,1,0         7n+0          7n+1 ~~ 7n+5         7n+6',
  '',
  ' TABLE 1 : PROGRAM PARAMETER',
  '+-----------+-------------------+-----------------------------------+',
  '|  DELAY                                                            |',
  '+-----------+-------------------+-----------------------------------+',
  '| 0         | Time              | 0~127                             |',
  '| 1  B7     | Sync              | 0,1=Off,On                        |',
  '|    B0~3   | Time Base         | 0~3=1/16,1/8,1/4,1/2              |',
  '| 2         | Tempo (MSB)       | 20~300                            |',
  '| 3         | (LSB)             |                                   |',
  '| 4~11      | VOICE1 DATA       | Voice parameter         (TABLE 2) |',
  '| 12~19     | VOICE2 DATA       | Voice parameter         (TABLE 2) |',
  '+-----------+-------------------+-----------------------------------+',
  '',
  ' TABLE 2 : VOICE PARAMETER',
  '+-----------+-------------------+-----------------------------------+',
  '|  PITCH                                                            |',
  '+-----------+-------------------+-----------------------------------+',
  '| +0        | Tune              | 64+/-50=0+/-50[cent]              |',
  '| +1        | Swing             | -100~+100                         |',
  '+-----------+-------------------+-----------------------------------+',
].join('\n');

test('Korg: ASCII tables, a byte shared by fields, a table placed twice, packing by its NOTE', () => {
  const pages = pagesOf(KORG);
  const tables = readDumpTables(pages);
  assert.deepEqual(tables.map((t) => t.number), [1, 2]);
  assert.deepEqual(tables[0].refs.map((r) => [r.from, r.to, r.table]), [[4, 11, 2], [12, 19, 2]]);
  const [time, sync, base, tempo] = tables[0].rows;
  assert.deepEqual([time.offset, time.section, time.range], [0, 'Delay', { min: 0, max: 127 }]);
  assert.deepEqual([sync.offset, sync.bits, sync.options.map((o) => o.label)], [1, { from: 7, to: 7 }, ['Off', 'On']]);
  assert.deepEqual([base.offset, base.bits, base.options.length], [1, { from: 0, to: 3 }, 4]);
  assert.deepEqual([tempo.name, tempo.size, tempo.range], ['Tempo', 2, { min: 20, max: 300 }]);
  assert.deepEqual(tables[1].rows[0].shown, { min: -50, max: 50, unit: 'cent' });
  assert.deepEqual(tables[1].rows[0].range, { min: 14, max: 114 });

  const packing = readPacking(pages);
  assert.equal(packing.order, 'msb-low-first');
  assert.deepEqual(packing.counts.map((c) => [c.unpacked, c.packed, c.fits]), [[20, 23, true]]);

  const format = readMessageFormat(pages);
  const [dump] = readDumps(pages, format);
  assert.match(dump.why, /NOTE 1, which names TABLE 1/);
  assert.deepEqual(dump.payload, { offset: 5, size: 20 });
  assert.equal(dump.packed, true);
  assert.equal(dump.request, 'current-program-dump-request');
  // TABLE 1's own rows, then TABLE 2's at both its places, each under the name it is placed by.
  assert.deepEqual(dump.rows.map((r) => `${r.offset} ${r.group}: ${r.name}`), [
    '0 Delay: Time', '1 Delay: Sync', '1 Delay: Time Base', '2 Delay: Tempo',
    '4 Voice 1: Pitch Tune', '5 Voice 1: Pitch Swing', '12 Voice 2: Pitch Tune', '13 Voice 2: Pitch Swing',
  ]);

  const { model } = build(pages);
  const made = model.dumps.find((d) => d.message);
  const at = (offset, bit) => made.layout.find((e) => e.offset === offset && (bit == null || e.codec?.slices?.[0]?.fromBit === bit));
  assert.deepEqual(at(1, 7).codec, { type: 'bitslice', slices: [{ byte: 0, fromBit: 7, toBit: 7, valueShift: 0 }] });
  assert.equal(at(2).size, 2);
  assert.equal(at(5).codec.signed, true);
  assert.deepEqual(dumpRoundTrip(made, model).failures, []);
});

test('a page whose names print apart from their numbers, and a table over a page break', () => {
  // A PDF's text can come out a column at a time: the numbers and values, then the names.
  const cell = (text, x0) => ({ text, x0, x1: x0 + text.length * 5 });
  const line = (n, ...cells) => ({ line: n, text: cells.map((c) => c.text).join('   '), cells, bbox: null });
  const pages = [
    { number: 7, lines: [
      line(1, cell('3.1 SDATA - Sound Data', 77)),
      line(2, cell('Index Range Value', 77), cell('Parameter', 280)),
      line(3, cell('0', 77), cell('0..127 0..127', 111), cell('Level', 268)),
      line(4, cell('1', 77), cell('0..127 -64..+63', 111)),
      line(5, cell('2', 77), cell('reserved', 111)),
      line(6, cell('3', 77), cell('0..127 -64..+63', 111)),
      line(7, cell('Pan', 280)),
      line(8, cell('Fine Tune', 270)),
      line(9, cell('12', 300)),
    ] },
    { number: 8, lines: [
      line(1, cell('Blofeld-like Manual', 40)),
      line(2, cell('4', 77), cell('0..127 0..127', 111), cell('Drive', 268)),
    ] },
  ];
  const [table] = readDumpTables(pages);
  assert.deepEqual(table.rows.map((r) => [r.offset, r.name]), [[0, 'Level'], [1, 'Pan'], [3, 'Fine Tune'], [4, 'Drive']]);
  assert.match(table.rows[1].notes.join(' '), /printed apart/);
});

test('what the synth shows, as tables print it', () => {
  assert.deepEqual(readShownValue('-64..+63'), { min: -64, max: 63 });
  assert.deepEqual(readShownValue('-200%..+196%'), { min: -200, max: 196, unit: '%' });
  assert.deepEqual(readShownValue('0+/-50[cent]'), { min: -50, max: 50, unit: 'cent' });
  assert.deepEqual(readShownValue('-127 to +127'), { min: -127, max: 127 });
  assert.equal(readShownValue('see 4.2'), null);
});

test('rows already in the profile keep their ids, and are laid out in the dump all the same', () => {
  const pages = pagesOf(WALDORF, WALDORF_DATA);
  const { model } = build(pages);
  const { rows } = findCandidates(pages);
  const again = addCandidatesToModel(model, rows, { file: 'xr7.txt' });
  assert.ok(again.ok, again.errors?.join('; '));
  assert.equal(again.added, 0);
  const dump = again.model.dumps.find((d) => d.message);
  assert.equal(dump.layout.length, 5);
});
