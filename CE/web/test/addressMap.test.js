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
import { formatToModel, readMessageFormat } from '../src/CE_Application/utils/manualFormat.js';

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
