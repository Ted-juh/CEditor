// The address map's blocks (utils/addressMap.js): where each block of parameters starts on the
// device, followed up the manual's own tables of blocks, and the parameters placed in scopes with
// that start as their base, then sent through the profile's change message (linkToFormat).
//
// The map here is written for this test, for a made-up synth, in the layout Roland prints: a top
// table of start addresses, a table of offsets under a block's name, then each block's parameters
// under its name, a value over several bytes marked "#" with its name beside its last byte.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readAddressMap, addressColumns, deviceAddress } from '../src/CE_Application/utils/addressMap.js';
import {
  addCandidatesToModel, candidatesToModel, changeShape, findCandidates, linkToFormat, readManualText,
} from '../src/CE_Application/utils/manualImport.js';
import { resolveParams } from '../src/CE_Application/generated/dpd/resolve.mjs';
import { formatToModel, planBlockDumps, readBlockTable, readMessageFormat } from '../src/CE_Application/utils/manualFormat.js';
import { assembleDump, dumpRoundTrip, parseDump } from '../src/CE_Application/generated/dpd/dumps.mjs';
import { buildRequests } from '../src/CE_Application/generated/dpd/emit-legacy-core.mjs';

const MAP = [
  '3. Parameter Address Map',
  '1. XR-7 (ModelID = 00H 00H 5AH)',
  '+---------------+--------------------------+',
  '| Start         |                          |',
  '|   Address     | Description              |',
  '|---------------+--------------------------|',
  '| 02 00 00 00   | Setup                    |',
  '| 30 00 00 00   | Temporary Program        |',
  '| 40 00 00 00   | User Program (1)         |',
  '| 40 01 00 00   | User Program (2)         |',
  '|      :        |                          |',
  '| 40 7F 00 00   | User Program (128)       |',
  '+---------------+--------------------------+',
  '* Program',
  '+---------------+--------------------------+',
  '| Offset        |                          |',
  '|   Address     | Description              |',
  '|   00 00 00    | Program Common           |',
  '|   00 02 00    | Program Voice 1          |',
  '|   00 04 00    | Program Voice 2          |',
  '|      :        |                          |',
  '|   00 10 00    | Program Voice 8          |',
  '|   00 20 00    | Program Echo             |',
  '+---------------+--------------------------+',
  '* Setup',
  '|   00 00 | 0aaa aaaa | Display Contrast   (1 - 10) |',
  '|#  00 01 | 0000 aaaa |                            |',
  '|         | 0000 bbbb | Global Tune   (0 - 255)    |',
  '|   00 03 | 0000 000a | Local Switch   (0 - 1)     |',
  '|         |           |   OFF, ON                  |',
  '* Program Common',
  '|   00 00 | 0aaa aaaa | Program Level   (0 - 127)  |',
  '|   00 01 | 0000 000a | Mono Switch   (0 - 1)      |',
  '|         |           |   OFF, ON                  |',
  '| 00 00 00 02 | Total Size                         |',
  '* Program Voice',
  '|   00 00 | 0aaa aaaa | Voice Level   (0 - 127)    |',
  '|   00 01 | 0aaa aaaa | Voice Pitch   (40 - 88)    |',
  '|   00 02 | 0aaa aaaa | (reserved)   (0 - 127)     |',
  '|   00 03 | 0000 00aa | Voice Mode   (0 - 3)       |',
  '|         |           |   POLY, MONO,              |',
  '|         |           |   LEGATO, UNISON           |',
  '|   00 04 | 0000 0aaa | Wave Select   (0 - 4)      |',
  '|         |           |   SAW, SQUARE, NOISE       |',
  'Program Echo',
  '|   00 00 | 0aaa aaaa | Echo Time   (0 - 127)      |',
  '* Mystery Block',
  '|   00 00 | 0aaa aaaa | Strange Level   (0 - 127)  |',
].join('\n');

const DT1 = {
  id: 'dt1', kind: 'sysex',
  template: ['F0', '41', '$deviceId', '00', '00', '5A', '12', '$address', '$encodedValue', '$checksum', 'F7'],
  checksum: { type: 'roland-7bit', from: '$address', to: '$encodedValue' },
};

const pages = () => readManualText(MAP).pages;

test('each block\'s start, followed up the tables of blocks by name', () => {
  const { blocks } = readAddressMap(pages());
  const at = (name) => {
    const b = blocks.get(name);
    return [b.base, b.stride, b.instances];
  };
  assert.deepEqual(at('Setup'), ['02 00 00 00', null, 1], 'from the top table');
  assert.deepEqual(at('Program Common'), ['30 00 00 00', null, 1], 'the Temporary program, not a user one');
  assert.deepEqual(at('Program Voice'), ['30 00 02 00', '00 00 02 00', 8], 'eight, counted to the last number past the ":"');
  assert.deepEqual(at('Program Echo'), ['30 00 20 00', null, 1], 'a name standing alone on its line is a heading too');
  assert.equal(blocks.get('Mystery Block').base, null);
  assert.match(blocks.get('Mystery Block').note, /No table of blocks names \u201cMystery Block\u201d/);
  assert.equal(deviceAddress(blocks.get('Program Voice'), [0, 1]), '30 00 02 01');
});

test('the rows: block tables are not parameters, each row in its block, a "#" value read from its name\'s line', () => {
  const { rows } = findCandidates(pages());
  const names = rows.map((r) => r.name);
  for (const block of ['Setup', 'Temporary Program', 'User Program (1)', 'Program Voice 1', 'Program Echo']) {
    assert.equal(names.includes(block), false, `${block}: a block, not a parameter`);
  }
  const by = Object.fromEntries(rows.map((r) => [r.name, r]));
  assert.equal(by['Voice Pitch'].group, 'Program Voice');
  assert.deepEqual(by['Voice Pitch'].address.bytes, [0, 1]);
  assert.match(by['Voice Pitch'].notes.join(' '), /starts at 30 00 02 00, 8 of them 00 00 02 00 apart\. On the device: 30 00 02 01 in the first/);
  assert.deepEqual(by['Global Tune'].address.bytes, [0, 1], 'the address from the "#" line above its name');
  assert.deepEqual(by['Global Tune'].spread, { bytes: 2, nibbles: true });
  assert.deepEqual(by['Global Tune'].range, { min: 0, max: 255 });
  assert.deepEqual(by['Local Switch'].options, [{ wire: 0, label: 'OFF' }, { wire: 1, label: 'ON' }], 'labels with no values, in order');
  assert.deepEqual(by['Voice Mode'].options.map((o) => `${o.wire}:${o.label}`), ['0:POLY', '1:MONO', '2:LEGATO', '3:UNISON'], 'wrapped over two lines');
  assert.equal(by['Wave Select'].options, null, 'three labels for five values are not guessed at');
  assert.match(by['Wave Select'].description, /SAW, SQUARE, NOISE/);
  assert.equal(by['(reserved)'].accepted, false);
  assert.equal(by['Strange Level'].group, 'Mystery Block');
  assert.match(by['Strange Level'].notes.join(' '), /where it starts is not known/);
});

test('into a profile: a scope a block, its start the base; sent only once the profile has the change message', () => {
  const { rows } = findCandidates(pages());
  const { ok, profile, errors } = candidatesToModel(rows, { label: 'XR-7' });
  assert.equal(ok, true, errors.join('; '));
  const voice = profile.scopes['program-voice'];
  assert.deepEqual([voice.base, voice.stride, voice.instances, voice.label], ['30 00 02 00', '00 00 02 00', 8, 'Program Voice']);
  assert.equal(profile.scopes['mystery-block'].base, undefined, 'no start to give');
  const tune = profile.scopes.setup.parameters.find((p) => p.name === 'Global Tune');
  assert.deepEqual([tune.encoding, tune.size], [{ type: 'nibbles', bytes: 2 }, 2]);
  const all = Object.values(profile.scopes).flatMap((s) => s.parameters);
  assert.equal(all.some((p) => p.access.write), false, 'no message to send them with yet');

  // The change message arrives (the manual's format, or the family's): the mapped ones send.
  profile.messageShapes = [DT1];
  assert.equal(changeShape(profile).id, 'dt1');
  const linked = linkToFormat(profile);
  assert.equal(linked, all.length - 1, 'all but the one whose block has no start');
  const strange = profile.scopes['mystery-block'].parameters[0];
  assert.equal(strange.access.write, false);
  const resolved = resolveParams(profile);
  const pitch = resolved.filter((p) => p.name === 'Voice Pitch');
  assert.equal(pitch.length, 8);
  assert.deepEqual(pitch.map((p) => p.absAddress).slice(0, 3), ['30 00 02 01', '30 00 04 01', '30 00 06 01']);
  assert.equal(pitch[2].wires.write.msg, 'dt1');
  assert.equal(resolved.find((p) => p.name === 'Global Tune').absAddress, '02 00 00 01');
});

test('a change message by another name is named on each parameter; one read back only is left alone', () => {
  const rows = findCandidates(pages()).rows;
  const { profile } = candidatesToModel(rows, { label: 'XR-7' });
  profile.messageShapes = [{ ...DT1, id: 'parameter-change' }, { id: 'request', kind: 'sysex', template: ['F0', '41', '$address', '$size', 'F7'] }];
  linkToFormat(profile);
  const level = profile.scopes['program-common'].parameters.find((p) => p.name === 'Program Level');
  assert.deepEqual(level.wires, [{ dir: 'write', msg: 'sysex', shape: 'parameter-change' }]);
  const contrast = profile.scopes.setup.parameters.find((p) => p.name === 'Display Contrast');
  contrast.wires = [];
  contrast.access.write = false;
  assert.equal(linkToFormat(profile), 0, 'nothing left to link, and a read-only one is not made to send');
});

test('added to a profile that inherits its DT1: linked at once, a name kept apart in each block', () => {
  const rows = findCandidates(readManualText(`${MAP}\n* Program Common 2\n|   00 00 | 0aaa aaaa | Voice Level   (0 - 127) |`).pages).rows;
  const model = { schemaVersion: 1, id: 'test.xr7', version: '0.1.0', kind: 'model', label: 'XR-7', scopes: { global: { kind: 'global', instances: 1, parameters: [] } } };
  const out = addCandidatesToModel(model, rows, { file: 'xr7.pdf' }, { merged: { ...model, messageShapes: [DT1] } });
  assert.equal(out.ok, true, out.errors.join('; '));
  assert.ok(out.linked > 0);
  assert.equal(out.skipped, 0, 'a "Voice Level" in another block is another parameter');
});

test('a format added after the parameters links them, and says how many', () => {
  const text = `${MAP}\nData Set 1 DT1 12H\nF0H 41H dev 00H 00H 5AH 12H aaH bbH ccH ddH eeH ... ffH sum F7H`;
  const manual = readManualText(text);
  const { profile } = candidatesToModel(findCandidates(manual.pages).rows, { label: 'XR-7' });
  const format = readMessageFormat(manual.pages);
  const chosen = format.shapes.map((s) => s.id);
  assert.ok(chosen.length, 'the DT1 diagram read');
  const out = formatToModel(profile, profile, format, { chosen, source: { file: 'xr7.pdf' } });
  assert.equal(out.ok, true, out.errors?.join('; '));
  assert.ok(out.linked >= 8, `linked ${out.linked}`);
});

test('two columns of address tables are read a column at a time; one table with a wide gap is not split', () => {
  const cell = (text, x0) => ({ text, x0, x1: x0 + text.length * 5 });
  const line = (n, left, right) => {
    const cells = [...left.map(([t, x]) => cell(t, x)), ...right.map(([t, x]) => cell(t, x + 320))];
    return { line: n, text: cells.map((c) => c.text).join('   '), cells, bbox: [0, n * 10, 600, n * 10 + 8] };
  };
  const row = (a, name) => [[`| ${a} | 0aaa aaaa |`, 10], [`${name} |`, 120]];
  const lines = [];
  for (let i = 0; i < 6; i += 1) lines.push(line(i + 1, row(`00 0${i}`, `Left ${i}`), row(`00 0${i}`, `Right ${i}`)));
  const split = addressColumns({ number: 1, lines });
  assert.equal(split.length, 12);
  assert.deepEqual([split[0].column, split[11].column], [0, 1]);
  assert.match(split[6].text, /Right 0/);

  // One table: the range in a column of its own far to the right, its rows cut by any split.
  const wide = [];
  for (let i = 0; i < 8; i += 1) {
    const cells = [cell(`| 00 0${i} | 0aaa aaaa | Name ${i}`, 10), cell('(0 - 127) |', 420)];
    wide.push({ line: i + 1, text: cells.map((c) => c.text).join('   '), cells });
  }
  assert.equal(addressColumns({ number: 1, lines: wide }), wide);
});

// The XR-7's map with its two messages: a block arrives as one DT1 at its start, an RQ1 asks for it.
const WITH_FORMAT = `${MAP}
Data Request 1 RQ1 11H
F0H 41H dev 00H 00H 5AH 11H aaH bbH ccH ddH ssH ttH uuH vvH sum F7H
Data Set 1 DT1 12H
F0H 41H dev 00H 00H 5AH 12H aaH bbH ccH ddH eeH ... ffH sum F7H
For example, F0 41 10 00 00 5A 12 30 00 00 00 63 6D F7 sets the Program Level to 99.`;

test('each block of the map is framed as the dump it arrives in, at its start, with the request that asks for it', () => {
  const manual = readManualText(WITH_FORMAT);
  const { profile } = candidatesToModel(findCandidates(manual.pages).rows, { label: 'XR-7' });
  assert.equal(profile.scopes['program-common'].size, '00 00 00 02', 'the declared Total Size, in the address width');
  const format = readMessageFormat(manual.pages);
  const out = formatToModel(profile, profile, format, { chosen: format.shapes.map((s) => s.id), source: { file: 'xr7.pdf' } });
  assert.equal(out.ok, true, out.errors?.join('; '));
  const dumps = out.model.dumps;
  const common = dumps.find((d) => d.name === 'Program Common');
  assert.deepEqual(common.message.matcher.prefix, ['F0', '41', '$deviceId', '00', '00', '5A', '12', '30', '00', '00', '00']);
  assert.deepEqual(common.message.payload, { offset: 11, size: 2 });
  assert.deepEqual(common.message.checksum, { type: 'roland-7bit', fromOffset: 7, toOffset: 12, byteOffset: 13 });
  assert.equal(common.message.completion.bytes, 15);
  // Each at its address, named as the profile resolves it (the scope's instance, then the parameter's id).
  const own = (scope, name) => profile.scopes[scope].parameters.find((p) => p.name === name).id;
  const level = `program-common.${own('program-common', 'Program Level')}`;
  assert.deepEqual(common.layout.map((e) => [e.param, e.offset]), [[level, 0], [`program-common.${own('program-common', 'Mono Switch')}`, 1]]);
  // One dump a voice, each at its own start.
  const voices = dumps.filter((d) => d.name.startsWith('Program Voice'));
  assert.equal(voices.length, 8);
  assert.deepEqual(voices.slice(0, 2).map((d) => d.message.matcher.prefix.slice(7).join(' ')), ['30 00 02 00', '30 00 04 00']);
  assert.ok(voices[1].layout.some((e) => e.param === `program-voice2.${own('program-voice', 'Voice Pitch')}` && e.offset === 1));
  assert.ok(!dumps.some((d) => d.name === 'Mystery Block'), 'no start, no dump');
  // No size declared: as far as the last parameter, and the screen is told.
  assert.equal(dumps.find((d) => d.name === 'Setup').message.payload.size, 4);
  assert.ok(out.blockNotes.some((n) => /Setup: the map gives no size/.test(n)));
  // Asked for with the RQ1: the block's start and size, the checksum filled.
  const asks = buildRequests(out.model, ['00', '00', '5A']);
  const ask = asks.find((r) => r.response?.dump === common.id);
  assert.deepEqual(ask.template, ['F0', '41', '$deviceId', '00', '00', '5A', '11', '30', '00', '00', '00', '00', '00', '00', '02', '4E', 'F7']);
  // Built and read back by the profile's own dump code.
  const resolved = { ...out.model, deviceId: '10' };
  for (const d of dumps) assert.deepEqual(dumpRoundTrip(d, resolved).failures, [], d.id);
  const bytes = assembleDump(common, { [level]: 99 }, resolved);
  assert.equal(bytes.length, 15);
  const back = parseDump(common, bytes, resolved);
  assert.equal(back.checksumStatus, 'ok');
  assert.equal(back.valuesById[level], 99);
});

test('the parameters added after the format frame the same dumps; a block whose rows overlap is not framed', () => {
  const manual = readManualText(`${WITH_FORMAT}\n* Program Echo\n|   00 00 | 0aaa aaaa | Echo Feedback   (0 - 127) |`);
  const format = readMessageFormat(manual.pages);
  const model = { schemaVersion: 1, id: 'test.xr7', version: '0.1.0', kind: 'model', label: 'XR-7', scopes: { global: { kind: 'global', instances: 1, parameters: [] } } };
  const first = formatToModel(model, model, format, { chosen: format.shapes.map((s) => s.id), source: { file: 'xr7.pdf' } });
  assert.equal(first.blocks, 0, 'no parameters, no blocks yet');
  const out = addCandidatesToModel(first.model, findCandidates(manual.pages).rows, { file: 'xr7.pdf' }, { merged: first.model });
  assert.equal(out.ok, true, out.errors.join('; '));
  assert.equal(out.blocks, 10, 'setup, common and eight voices');
  assert.ok(out.model.dumps.find((d) => d.name === 'Program Common').request);
  assert.ok(!out.model.dumps.some((d) => d.name === 'Program Echo'));
  assert.ok(out.blockNotes.some((n) => /Program Echo: .* shares address 00 00/.test(n)), out.blockNotes.join(' | '));
  // Added again: framed in place, not twice.
  const again = addCandidatesToModel(out.model, findCandidates(manual.pages).rows, { file: 'xr7.pdf' }, { merged: out.model });
  assert.equal(again.model.dumps.length, out.model.dumps.length);
});

// A bulk dump table written the way Yamaha lays one out: each block's byte count, in decimal and hex,
// then its top address; a run of parts as its first, colons and its last with the byte that counts.
const BULK = [
  'Bulk Dump Block',
  'Model ID = 7F 33',
  'Byte Count   Top Address',
  'Parameter Block   Description',
  'Dec   Hex   High   Mid   Low',
  'SYSTEM   System   40   28   00   00   00',
  'SONG   Bulk Header   0   00   0E   mm   nn',
  'COMMON   Common   32   20   30   00   00',
  'PART   Part 1   24   18   31   00   00',
  ':   :',
  'Part 4   03',
  'Bulk Footer   0   00   0F   mm   nn',
  'Message Type   Data',
  'Bulk Dump   F0, 43, 0n, id, id, bh, bl, ah, am, al, dt, ..., cc, F7',
  'Bulk Request   F0, 43, 2n, id, id, ah, am, al, F7',
  'Parameter Change   F0, 43, 1n, id, id, ah, am, al, dt, ... F7',
  'n: Device Number',
  'id: Model ID',
  'bh: Byte Count High',
  'bl: Byte Count Low',
  'ah: Parameter Address High',
  'am: Parameter Address Middle',
  'al: Parameter Address Low',
  'dt: Data',
  'cc: Check Sum',
  'The Check sum is the value that results in a value of 0 for the lower 7 bits when the Byte Count, Start Address, Data and Check sum itself are added.',
].join('\n');

test('a bulk dump table: each block framed at its top address, its parts one dump each, asked for by the bulk request', () => {
  const manual = readManualText(BULK);
  const blocks = readBlockTable(manual.pages);
  assert.deepEqual(blocks.map((b) => [b.name, b.base, b.size, b.instances, b.stride ?? null]), [
    ['System', '00 00 00', 40, 1, null],
    ['Song Common', '30 00 00', 32, 1, null],
    ['Song Part', '31 00 00', 24, 4, '00 01 00'],
  ]);
  const format = readMessageFormat(manual.pages);
  const model = { schemaVersion: 1, id: 'test.yx', version: '0.1.0', kind: 'model', label: 'YX', scopes: { global: { kind: 'global', instances: 1, parameters: [] } } };
  const chosen = format.shapes.map((s) => s.id);
  const plan = planBlockDumps(model, model, format, chosen);
  assert.deepEqual(plan.blocks.map((b) => [b.name, b.address, b.size, b.instances, b.frameOnly]), [
    ['System', '00 00 00', 40, 1, true], ['Song Common', '30 00 00', 32, 1, true], ['Song Part', '31 00 00', 24, 4, true],
  ]);
  const out = formatToModel(model, model, format, { chosen, source: { file: 'yx.pdf' } });
  assert.equal(out.ok, true, out.errors?.join('; '));
  assert.equal(out.blocks, 6);
  const part2 = out.model.dumps.find((d) => d.name === 'Song Part 2');
  assert.equal(part2.frameOnly, true);
  // The byte count before the address, and the checksum from it.
  assert.deepEqual(part2.message.matcher.prefix.slice(5), ['00', '18', '31', '01', '00']);
  assert.deepEqual(part2.message.checksum, { type: 'roland-7bit', fromOffset: 5, toOffset: 33, byteOffset: 34 });
  const ask = buildRequests(out.model, ['7F', '33']).find((r) => r.response?.dump === part2.id);
  assert.deepEqual(ask.template, ['F0', '43', '20', '7F', '33', '31', '01', '00', 'F7']);
});
