// manualFormat.js reads how a device's SysEx messages are built from its manual. These pages are
// written the way each maker lays the section out (Roland's diagrams across a line, Yamaha's byte
// tables in binary and hex, Korg's ruled tables, Waldorf's indexed tables with $ values, Sequential's
// split binary), and each test checks what the reader takes from them: the template, the parts, and
// the checksum, proven by a printed example where the page has one.

import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { readByteToken, readMessageFormat, findMessages } from '../src/CE_Application/utils/manualFormat.js';
import { computeChecksum } from '../src/CE_Application/utils/checksums.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const page = (number, text) => ({ number, lines: text.split('\n').map((t, i) => ({ line: i + 1, text: t })) });
const shape = (format, command) => format.shapes.find((s) => s.command === command);

test('a byte token is read in each way manuals print one', () => {
  assert.deepEqual(readByteToken('F0H'), { kind: 'byte', value: 0xf0, text: 'F0H' });
  assert.equal(readByteToken('0x41').value, 0x41);
  assert.equal(readByteToken('$3E').value, 0x3e);
  assert.equal(readByteToken('1nH').kind, 'nibble');
  assert.equal(readByteToken('3g').kind, 'nibble');
  assert.equal(readByteToken('aaH').kind, 'placeholder');
  assert.equal(readByteToken('$xx').kind, 'placeholder');
  assert.equal(readByteToken('11110000').value, 0xf0);
  assert.equal(readByteToken('0sssnnnn').kind, 'placeholder');
  assert.equal(readByteToken('0vvvvvvv').kind, 'placeholder');
  assert.equal(readByteToken('0001nnnn').kind, 'nibble');
  assert.equal(readByteToken('sum').kind, 'checksum');
  assert.equal(readByteToken('...').kind, 'more');
  assert.equal(readByteToken('D-50'), null);
});

test('Roland: diagrams across a line, the model ID in words, the checksum proven by the printed example', () => {
  const format = readMessageFormat([
    page(108, [
      '1. Data Set 1 DT1 (12H)',
      'F0H 41H 0nH 14H 12H aaH bbH ccH ddH ... eeH sum F7H',
      'The model ID of the D-50 is 14H.',
      '2. Request Data 1 RQ1 (11H)',
      'F0H 41H 0nH 14H 11H aaH bbH ccH ssH ttH uuH sum F7H',
    ].join('\n')),
    page(109, [
      'The checksum is the value which, when added to the address and data, gives 0 in the lower 7 bits.',
      'Example: set the Upper Partial 1 WG Pitch Coarse to 24',
      'F0 41 00 14 12 00 00 00 18 68 F7',
    ].join('\n')),
  ]);
  assert.equal(format.manufacturer.name, 'Roland');
  assert.deepEqual(format.modelId.bytes, [0x14]);
  assert.equal(format.addressBytes, 3);
  assert.deepEqual(shape(format, 0x12).template, ['F0', '41', '$deviceId', '14', '12', '$address', '$encodedValue', '$checksum', 'F7']);
  assert.deepEqual(shape(format, 0x11).template, ['F0', '41', '$deviceId', '14', '11', '$address', '$size', '$checksum', 'F7']);
  assert.equal(shape(format, 0x11).request, true);
  assert.equal(format.checksum.type, 'roland-7bit');
  assert.equal(format.checksum.proof, 'example');
  assert.equal(format.checksum.examples[0].page, 109);
});

test('Yamaha: a byte table in binary and hex, a dump whose checksum covers the data alone', () => {
  // A one-voice dump, its checksum over the 155 data bytes, not the byte count before them.
  const data = Array.from({ length: 155 }, (_, i) => (i * 7) % 100);
  const sum = computeChecksum('roland-7bit', data);
  const hex = (n) => n.toString(16).toUpperCase().padStart(2, '0');
  const example = ['F0', '43', '00', '00', '01', '1B', ...data.map(hex), hex(sum), 'F7'].join(' ');
  const format = readMessageFormat([
    page(52, [
      'SYSTEM EXCLUSIVE MESSAGES',
      '(1) Parameter change',
      '11110000  F0H  Status byte - start sysex',
      '0iiiiiii  43H  ID # (i=67; Yamaha)',
      '0sssnnnn  1nH  Sub-status (s=1) & channel number (n=0; ch1)',
      '0gggggpp       Parameter group # (g=0; voice, g=2; function)',
      '0ppppppp       Parameter #',
      '0ddddddd       Data byte',
      '11110111  F7H  Status - end sysex',
      '',
      '(2) Bulk data for 1 voice',
      '11110000  F0H  Status byte - start sysex',
      '0iiiiiii  43H  ID # (i=67; Yamaha)',
      '0sssnnnn  0nH  Sub-status (s=0) & channel number (n=0; ch1)',
      '0fffffff  00H  Format number (f=0; 1 voice)',
      '0bbbbbbb  01H  Byte count MS byte',
      '0bbbbbbb  1BH  Byte count LS byte (b=155; 1 voice)',
      '0ddddddd  ***  Data byte 1',
      '   |       |      |',
      '0ddddddd  ***  Data byte 155',
      '0eeeeeee  ***  Checksum (masked 2\'s comp. of sum of 155 bytes)',
      '11110111  F7H  Status - end sysex',
    ].join('\n')),
    page(53, ['Example of a one-voice dump:', example].join('\n')),
  ]);
  assert.equal(format.manufacturer.name, 'Yamaha');
  const change = format.shapes[0];
  assert.deepEqual(change.template, ['F0', '43', '$deviceId', '$address', '$encodedValue', 'F7']);
  const dump = format.shapes[1];
  assert.deepEqual(dump.template, ['F0', '43', '$deviceId', '00', '01', '1B', '$encodedValue', '$checksum', 'F7']);
  assert.equal(format.checksum.type, 'roland-7bit');
  assert.equal(format.checksum.proof, 'example');
  // The range the example proved: the data, after the byte count.
  assert.equal(format.checksum.examples[0].from, 6);
});

test('Korg: a ruled table with a global channel, no checksum', () => {
  const format = readMessageFormat([
    page(14, [
      '(1) CURRENT PROGRAM DATA DUMP REQUEST                    R',
      '+----------+------------------------------------------+',
      '|   Byte   |  Description                             |',
      '+----------+------------------------------------------+',
      '| F0       | Exclusive Status                         |',
      '| 42       | KORG ID                                  |',
      '| 3g       | Format ID   (g:Global Channel)           |',
      '| 58       | MS2000 Series ID                         |',
      '| 10       | Current Program Data Dump Request  10H   |',
      '| F7       | End of Exclusive                         |',
      '+----------+------------------------------------------+',
      '',
      '(2) PARAMETER CHANGE                                   R/T',
      '| F0       | Exclusive Status                         |',
      '| 42       | KORG ID                                  |',
      '| 3g       | Format ID   (g:Global Channel)           |',
      '| 58       | MS2000 Series ID                         |',
      '| 41       | Parameter Change  41H                    |',
      '| 0ppppppp | Parameter No. (LSB)                      |',
      '| 0ppppppp | Parameter No. (MSB)                      |',
      '| 0vvvvvvv | Value (LSB)                              |',
      '| 0vvvvvvv | Value (MSB)                              |',
      '| F7       | End of Exclusive                         |',
    ].join('\n')),
  ]);
  assert.equal(format.manufacturer.name, 'Korg');
  const request = shape(format, 0x10);
  assert.deepEqual(request.template, ['F0', '42', '$deviceId', '58', '10', 'F7']);
  assert.equal(request.request, true);
  assert.deepEqual(shape(format, 0x41).template, ['F0', '42', '$deviceId', '58', '41', '$address', '$encodedValue', 'F7']);
  assert.deepEqual(format.modelId.bytes, [0x58]);
  assert.equal(format.checksum.type, 'none');
});

test('Waldorf: an indexed table with $ values, a data block by its range, a sum checksum in words', () => {
  const format = readMessageFormat([
    page(4, [
      'SNDR - Sound Request',
      'Index  Label  Value  Description',
      '0      EXC    $F0    Start of System Exclusive',
      '1      IDW    $3E    Waldorf Music',
      '2      IDE    $13    Blofeld ID',
      '3      DEV    $00    Device ID',
      '4      MSG    $00    Message ID (SNDR)',
      '5      BB     $xx    Bank Number',
      '6      NN     $xx    Program Number',
      '7      EOX    $F7    End of Exclusive',
      '',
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
      'The checksum is the sum of all bytes of SDATA & 0x7F.',
    ].join('\n')),
  ]);
  assert.equal(format.manufacturer.name, 'Waldorf');
  assert.deepEqual(format.modelId.bytes, [0x13]);
  const request = shape(format, 0x00);
  assert.deepEqual(request.template.slice(0, 5), ['F0', '3E', '13', '$deviceId', '00']);
  const dump = shape(format, 0x10);
  assert.ok(dump.template.includes('$encodedValue'));
  assert.equal(dump.template.at(-2), '$checksum');
  assert.equal(format.checksum.type, 'sum-7bit');
  assert.equal(format.checksum.proof, 'words');
});

test('Sequential: binary split in nibbles, a one-byte manufacturer ID, no checksum', () => {
  const format = readMessageFormat([
    page(70, [
      'Program Data Dump',
      'Status      Description',
      '1111 0000   System Exclusive (SysEx)',
      '0000 0001   DSI ID',
      '0010 0011   Prophet 08 ID',
      '0000 0010   Program Data',
      '0000 00vv   Bank Number: 0 - 1',
      '0vvv vvvv   Program Number: 0 - 127',
      '0vvv vvvv   439 bytes expanded to 7-bit format',
      '1111 0111   End of Exclusive (EOX)',
    ].join('\n')),
  ]);
  assert.equal(format.manufacturer.name, 'Sequential');
  assert.deepEqual(format.modelId.bytes, [0x23]);
  assert.deepEqual(format.shapes[0].template.slice(0, 4), ['F0', '01', '23', '02']);
  assert.equal(format.checksum.type, 'none');
});

test('a page of prose and parameter tables gives no message format', () => {
  const format = readMessageFormat([page(1, 'Cutoff  74  0-127\nResonance  71  0-127\nThe D-50 has 64 patches.')]);
  assert.equal(format.shapes.length, 0);
  assert.equal(format.manufacturer, null);
  assert.equal(findMessages([page(1, 'Press F1 to F7 to choose a tone.')]).length, 0);
});

// Every Roland profile tool keeps the example messages its manual prints, byte for byte; a diagram
// in Roland's form with each one's model ID and address width must prove roland-7bit on all of them.
test('Roland: the printed examples of every profiled synth prove the checksum', async () => {
  const dir = path.resolve(here, '../../../tools/profiles/roland/synths');
  const files = fs.readdirSync(dir).filter((f) => f.endsWith('.mjs'));
  let proven = 0;
  const maps = path.resolve(dir, '../maps');
  for (const file of files) {
    const synth = (await import(pathToFileURL(path.join(dir, file)).href)).default;
    if (!synth?.examples?.length || !synth.map || !fs.existsSync(path.join(maps, `${synth.map}.json`))) continue;
    const model = JSON.parse(fs.readFileSync(path.join(maps, `${synth.map}.json`), 'utf8')).modelId;
    const format = readMessageFormat([page(1, [
      'Data Set 1 DT1 12H',
      `F0H 41H dev ${model.split(' ').map((b) => `${b}H`).join(' ')} 12H aaH bbH ccH ddH eeH ... ffH sum F7H`,
      ...synth.examples.map((e) => `Example: ${e.expectedHex}`),
    ].join('\n'))]);
    assert.equal(format.checksum?.id, 'roland-7bit', file);
    assert.equal(format.checksum.proof, 'example', file);
    assert.equal(format.checksum.examples.length, synth.examples.length, file);
    assert.deepEqual(format.checksum.alsoFits, [], file);
    proven += 1;
  }
  assert.ok(proven >= 40, `only ${proven} synths had an example to prove with`);
});
