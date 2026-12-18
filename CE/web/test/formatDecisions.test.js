// formatDecisions.js sets out each part a manual explains in prose as one decision with its proof:
// the checksum tried against every example the manual prints, the values the synth shows read from
// beside the ones it sends, and the values over one byte read from their bit patterns. The pages here
// are written for these tests, in the way the makers lay the sections out.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readMessageFormat, formatToModel } from '../src/CE_Application/utils/manualFormat.js';
import { checksumDecision, chosenChecksum, checksumOptions, longDecision, shownDecision } from '../src/CE_Application/utils/formatDecisions.js';
import { candidatesToModel, findCandidates, readManualText, readShown } from '../src/CE_Application/utils/manualImport.js';

const D50 = [
  'MIDI IMPLEMENTATION',
  '1. Data Set 1 DT1 (12H)',
  'F0H 41H 0nH 14H 12H aaH bbH ccH ddH ... eeH sum F7H',
  'The model ID of the D-50 is 14H.',
  '2. Request Data 1 RQ1 (11H)',
  'F0H 41H 0nH 14H 11H aaH bbH ccH ssH ttH uuH sum F7H',
  'The checksum is the value that results in a value of 0 for the lower 7 bits when the address, size and checksum are added.',
  'Example: F0 41 00 14 12 00 00 00 18 68 F7',
  'Example: F0 41 00 14 12 00 01 0A 29 4C F7',
].join('\n');
const formatOf = (text) => readMessageFormat(readManualText(text).pages);

test('the checksum: tried against each printed example, proved when every one gives it', () => {
  const format = formatOf(D50);
  const decision = checksumDecision(format);
  assert.equal(decision.chosen.key, 'roland-7bit|address');
  assert.equal(decision.verdict, 'proved');
  assert.deepEqual(decision.evidence.filter((e) => e.ok !== null).map((e) => [e.shape, e.given, e.computed, e.ok]), [['dt1', 0x68, 0x68, true], ['dt1', 0x4c, 0x4c, true]]);
  assert.match(decision.words[0].text, /lower 7 bits/);
  // The short list: each kind the engine computes, from each part before the checksum, and none.
  assert.deepEqual(checksumOptions(format).map((o) => o.key), [
    'roland-7bit|address', 'roland-7bit|size', 'roland-7bit|data', 'sum-7bit|address', 'sum-7bit|size', 'sum-7bit|data', 'xor|address', 'xor|size', 'xor|data', 'none',
  ]);
});

test('a checksum chosen against the examples is contradicted, with the nearest answer offered', () => {
  const format = formatOf(D50);
  const wrong = checksumDecision(format, { choice: 'xor|address' });
  assert.equal(wrong.verdict, 'contradicted');
  assert.equal(wrong.evidence.find((e) => e.ok === false).computed, 0x18 ^ 0);
  assert.equal(wrong.closest.key, 'roland-7bit|address');
  // The choice is what Add writes.
  const decided = { ...format, checksum: chosenChecksum(format, wrong) };
  const { model } = formatToModel({ schemaVersion: 1, id: 'test.d50', version: '0.1.0', kind: 'model', label: 'D-50', scopes: {} }, null, decided, { chosen: ['dt1'] });
  assert.deepEqual(model.messageShapes[0].checksum, { type: 'xor', from: '$address', to: '$encodedValue' });

  // A misprinted example: the answer that fits the others is still the nearest, and the one it misses says by which byte.
  const misprint = formatOf(D50.replace('29 4C F7', '29 4D F7'));
  const d = checksumDecision(misprint);
  assert.equal(d.verdict, 'contradicted');
  const miss = d.evidence.find((e) => e.ok === false);
  assert.deepEqual([miss.given, miss.computed], [0x4d, 0x4c]);
});

test('no example: the words decide, and name where the sum starts; no checksum byte drawn at all is proof of none', () => {
  const blofeld = [
    'SNDD - Sound Dump',
    'Index  Label  Value  Description',
    '0      EXC    $F0    Start of System Exclusive',
    '1      IDW    $3E    Waldorf Music',
    '2      IDE    $13    Blofeld ID',
    '3      DEV    $00    Device ID',
    '4      MSG    $10    Message ID (SNDD)',
    '5      BB     $xx    Bank Number',
    '6      NN     $xx    Program Number',
    '7-386  SDATA         380 bytes of sound data',
    '387    CHK    $7F    Checksum',
    '388    EOX    $F7    End of Exclusive',
    '',
    'CHK   SDATA & 7Fh   Checksum',
  ].join('\n');
  const d = checksumDecision(formatOf(blofeld));
  assert.equal(d.verdict, 'words');
  assert.equal(d.chosen.type, 'sum-7bit');
  assert.equal(d.chosen.fromRole, 'data');

  const korg = ['PARAMETER CHANGE', 'F0H 42H 3nH 58H 41H ppH ppH vvH vvH F7H', 'PROGRAM DATA DUMP REQUEST', 'F0H 42H 3nH 58H 10H F7H'].join('\n');
  const none = checksumDecision(formatOf(korg));
  assert.equal(none.chosen.type, 'none');
  assert.equal(none.verdict, 'proved');
  assert.equal(none.drawnWithout, true);
});

test('a confirmed shape in the profile is the synth\'s word on the checksum', () => {
  const format = { ...formatOf(D50), examples: [] };
  const merged = { messageShapes: [{ id: 'dt1', kind: 'sysex', template: ['F0', '41', '$deviceId', '$modelId', '12', '$address', '$encodedValue', '$checksum', 'F7'], checksum: { type: 'roland-7bit', from: '$address', to: '$encodedValue' }, provenance: { verifiedOnHardware: true } }] };
  const d = checksumDecision(format, { merged });
  assert.deepEqual(d.synth, ['dt1']);
  assert.equal(d.verdict, 'proved');
});

const MAP = [
  '3. Parameter Address Map',
  '1. XR-7 (ModelID = 00H 00H 5AH)',
  '| Start Address | Description              |',
  '| 30 00 00 00   | Temporary Program        |',
  '* Temporary Program',
  '|   00 00 | 0aaa aaaa | Program Level   (0 - 127)  |',
  '|   00 01 | 0aaa aaaa | Octave Shift   (61 - 67)   |',
  '|         |           |   -3 - +3                  |',
  '|   00 02 | 0aaa aaaa | Fine Tune   (1 - 127)      |',
  '|         |           |   -63 - +63                |',
  '|#  00 03 | 0000 aaaa |                            |',
  '|         | 0000 bbbb |                            |',
  '|         | 0000 cccc |                            |',
  '|         | 0000 dddd | Master Tune   (24 - 2024)  |',
  '|         |           |   -100.0 - +100.0 [cent]   |',
  '|   00 07 | 0aaa aaaa | Tempo   (5 - 127)          |',
  '|         |           |   5 - 127 BPM              |',
  '|   00 08 | 0000 000a | Mono Switch   (0 - 1)      |',
  '|         |           |   OFF, ON                  |',
].join('\n');

test('the value the synth shows, printed under the one sent, is kept as the parameter\'s display', () => {
  assert.deepEqual(readShown('-63 - +63'), { min: -63, max: 63 });
  assert.deepEqual(readShown('-100.0 - +100.0 [cent]'), { min: -100, max: 100, unit: 'cent', precision: 1 });
  assert.deepEqual(readShown('5 - 300 BPM'), { min: 5, max: 300, unit: 'BPM' });
  assert.equal(readShown('1 - 16'), null, 'a plain range at or above zero is not a shown value');
  assert.equal(readShown('32 - 127 ASCII'), null);

  const rows = findCandidates(readManualText(MAP).pages).rows;
  const by = (name) => rows.find((r) => r.name === name);
  assert.deepEqual(by('Octave Shift').shown, { min: -3, max: 3 });
  assert.deepEqual(by('Master Tune').shown, { min: -100, max: 100, unit: 'cent', precision: 1 });
  assert.equal(by('Mono Switch').shown, undefined);

  const d = shownDecision(rows);
  assert.equal(d.count, 4);
  assert.deepEqual(d.evidence.map((g) => [g.key, g.count]), [['less 64', 2], ['scaled', 1], ['unit', 1]]);
  assert.match(d.evidence[0].rows[0].shown, /-3 - \+3/);

  const { profile } = candidatesToModel(rows, { label: 'XR-7' });
  const params = Object.values(profile.scopes).flatMap((s) => s.parameters);
  const p = (name) => params.find((x) => x.name === name);
  assert.deepEqual(p('Octave Shift').display, { format: 'number', min: -3, max: 3 });
  assert.equal(p('Octave Shift').valueType, 'signed');
  assert.deepEqual(p('Tempo').display, { format: 'number', unit: 'BPM' });
  assert.deepEqual(p('Master Tune').encoding, { type: 'nibbles', bytes: 4 });
  // Chosen to show the number sent: no display written.
  const plain = candidatesToModel(rows, { label: 'XR-7', values: { shown: false, long: null } }).profile;
  assert.equal(Object.values(plain.scopes).flatMap((s) => s.parameters).find((x) => x.name === 'Octave Shift').display, undefined);
});

test('values over one byte: nibbles where each line reads 0000 aaaa, and a split chosen for the others', () => {
  const rows = findCandidates(readManualText(MAP).pages).rows;
  const d = longDecision(rows);
  assert.equal(d.nibbled.count, 1);
  assert.equal(d.nibbled.rows[0].name, 'Master Tune');
  assert.equal(d.verdict, 'read');

  // Two seven-bit bytes: read back only, unless a split is chosen.
  const two = MAP.replace(
    '|   00 07 | 0aaa aaaa | Tempo   (5 - 127)          |\n|         |           |   5 - 127 BPM              |',
    '|#  00 07 | 0000 000a |                            |\n|         | 0bbb bbbb | Tempo   (20 - 250)         |',
  );
  const rows2 = findCandidates(readManualText(two).pages).rows;
  const tempo = rows2.find((r) => r.name === 'Tempo');
  assert.deepEqual(tempo.spread, { bytes: 2, nibbles: false });
  assert.equal(longDecision(rows2).verdict, 'open');
  const readOnly = candidatesToModel(rows2, { label: 'XR-7' }).profile;
  const t1 = Object.values(readOnly.scopes).flatMap((s) => s.parameters).find((x) => x.name === 'Tempo');
  assert.deepEqual([t1.size, t1.wires, t1.encoding], [2, [], undefined]);
  const chosen = candidatesToModel(rows2, { label: 'XR-7', values: { shown: true, long: 'u14' } }).profile;
  const t2 = Object.values(chosen.scopes).flatMap((s) => s.parameters).find((x) => x.name === 'Tempo');
  assert.deepEqual([t2.size, t2.encoding, t2.wires], [2, { type: 'u14' }, undefined]);
});
