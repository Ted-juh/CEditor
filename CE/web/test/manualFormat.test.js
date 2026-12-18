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
import { readByteToken, readMessageFormat, findMessages, formatPlan, formatToModel, shapeChecksum } from '../src/CE_Application/utils/manualFormat.js';
import { computeChecksum } from '../src/CE_Application/utils/checksums.js';
import { newProfileModel } from '../src/CE_Application/editor/dpd/dpdNewProfile.js';
import { resolveModel } from '../src/CE_Application/generated/dpd/resolve.mjs';
import { legacyToDpd } from '../src/CE_Application/generated/dpd/from-legacy-core.mjs';
import { validateProfile } from '../src/CE_Application/generated/dpd/validate.mjs';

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
  assert.deepEqual(shape(format, 0x12).template, ['F0', '41', '$deviceId', '$modelId', '12', '$address', '$encodedValue', '$checksum', 'F7']);
  assert.deepEqual(shape(format, 0x11).template, ['F0', '41', '$deviceId', '$modelId', '11', '$address', '$size', '$checksum', 'F7']);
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
  assert.deepEqual(request.template, ['F0', '42', '$deviceId', '$modelId', '10', 'F7']);
  assert.equal(request.request, true);
  assert.deepEqual(shape(format, 0x41).template, ['F0', '42', '$deviceId', '$modelId', '41', '$address', '$encodedValue', 'F7']);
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
  assert.deepEqual(request.template.slice(0, 5), ['F0', '3E', '$modelId', '$deviceId', '00']);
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
  assert.deepEqual(format.shapes[0].template.slice(0, 4), ['F0', '01', '$modelId', '02']);
  assert.equal(format.checksum.type, 'none');
});

// The layouts below are the ones real manuals were found to use (GAIA SH-01, FA-06, MX49, Motif ES,
// microKORG, Mopho, Blofeld): written afresh here in the same form, not copied.

test('a two-column page is read a column at a time, and a diagram set as a table wraps before its F7', () => {
  // A text PDF gives lines across the whole page: the left column's lines fall between the right's.
  const cell = (text, x0) => ({ text, x0, x1: x0 + text.length * 5 });
  const lines = [
    [cell('Status', 310), cell('Data byte', 370), cell('Status', 500)],
    [cell('llH', 40), cell('Master Volume lower byte', 100)],
    [cell('F0H', 310), cell('41H, dev, 00H, 00H, 41H, 12H, aaH, bbH,', 370), cell('F7H', 500)],
    [cell('mmH', 40), cell('Master Volume upper byte', 100)],
    [cell('ccH, ddH, eeH, ... ffH, sum', 370)],
    [cell('F7H', 40), cell('EOX', 100)],
    [cell('Byte', 310), cell('Explanation', 370)],
    [cell('F0H', 40), cell('7FH, 7FH, 04H, 01H, llH, mmH', 100), cell('F7H', 250)],
    [cell('dev', 310), cell('Device ID', 370)],
    [cell('Byte', 40), cell('Remarks', 100)],
    [cell('aaH', 310), cell('Address MSB', 370)],
    [cell('F0H', 40), cell('Exclusive status', 100)],
  ].map((cells, i) => ({ line: i + 1, text: cells.map((c) => c.text).join('   '), cells }));
  const format = readMessageFormat([{ number: 5, lines }, page(6, 'Example: F0 41 10 00 00 41 12 01 00 00 03 01 7B F7')]);
  assert.equal(format.addressBytes, 4);
  assert.deepEqual(format.shapes[0].template, ['F0', '41', '$deviceId', '$modelId', '12', '$address', '$encodedValue', '$checksum', 'F7']);
  assert.deepEqual(format.modelId.bytes, [0, 0, 0x41]);
  assert.equal(format.checksum.proof, 'example');
});

test('Yamaha: a legend names the bytes, a byte table gives the model ID, the kind of message is in the device byte', () => {
  const format = readMessageFormat([
    page(54, [
      '|   |   F0H 43H 0nH 7FH 1AH bhH blH ahH amH alH ddH....ddH ccH F7H',
      '|   F0H 43H 1nH 7FH 1AH ahH amH alH ddH.....ddH F7H',
    ].join('\n')),
    page(55, [
      '(3-6-6) PARAMETER REQUEST',
      '11110000   F0   Exclusive Status',
      '01000011   43   YAMAHA ID',
      '0011nnnn   3n   Device Number',
      '01111111   7F   Model ID',
      '00011011   1A   Model ID',
      '0aaaaaaa   aaaaaaa   Address High',
      '0aaaaaaa   aaaaaaa   Address Mid',
      '0aaaaaaa   aaaaaaa   Address Low',
      '11110111   F7   End of Exclusive',
      'The Check sum is the value that results in a value of 0 for the lower 7 bits when the Byte Count, Start Address,',
      'Data and Check sum itself are added.',
    ].join('\n')),
    page(57, [
      'Bulk Dump   F0, 43, 0n, id, id, bh, bl, ah, am, al, dt, …, cc, F7',
      'id: Model ID',
      'bh: Byte Count High',
      'dt: Data',
      'cc: Check Sum of Data',
    ].join('\n')),
  ]);
  // The binary column says 1B where the hex says 1A: the hex, which the diagrams agree with, wins.
  assert.deepEqual(format.modelId.bytes, [0x7f, 0x1a]);
  const dump = format.shapes.find((s) => s.deviceHigh === 0x00);
  assert.deepEqual(dump.template, ['F0', '43', '$deviceId', '$modelId', '$size', '$address', '$encodedValue', '$checksum', 'F7']);
  assert.equal(dump.request, false);
  const change = format.shapes.find((s) => s.deviceHigh === 0x10);
  assert.deepEqual(change.template, ['F0', '43', '$deviceId', '$modelId', '$address', '$encodedValue', 'F7']);
  const request = format.shapes.find((s) => s.deviceHigh === 0x30);
  assert.equal(request.request, true);
  assert.equal(format.addressBytes, 3);
  assert.equal(format.checksum.type, 'roland-7bit');
  assert.equal(format.checksum.proof, 'words');
});

test('Korg: the header in one row, a function a table, a fixed byte after the command', () => {
  const format = readMessageFormat([page(1, [
    '(5) PROGRAM WRITE REQUEST                                          R',
    '+----------------+--------------------------------------------------+',
    '| F0,42,3g,58    | EXCLUSIVE HEADER                                 |',
    '| 0001 0001 (11) | PROGRAM WRITE REQUEST                  11H       |',
    '| 0000 0000 (00) |                                                  |',
    '| 0ppp pppp (pp) | Destination Program No.(0~127)                   |',
    '| 1111 0111 (F7) | EOX                                              |',
    '+----------------+--------------------------------------------------+',
    '(6) CURRENT PROGRAM DATA DUMP                                    R/T',
    '| F0,42,3g,58    | EXCLUSIVE HEADER                                 |',
    '| 0100 0000 (40) | CURRENT PROGRAM DATA DUMP              40H       |',
    '| 0ddd dddd (dd) | Data                                  (NOTE 1,5) |',
    '|     :          |  :                                               |',
    '| 1111 0111 (F7) | EOX                                              |',
  ].join('\n'))]);
  assert.deepEqual(format.modelId.bytes, [0x58]);
  assert.deepEqual(shape(format, 0x11).template, ['F0', '42', '$deviceId', '$modelId', '11', '00', '$slot', 'F7']);
  assert.equal(shape(format, 0x11).commandName, 'PROGRAM WRITE REQUEST');
  assert.deepEqual(shape(format, 0x40).template, ['F0', '42', '$deviceId', '$modelId', '40', '$encodedValue', 'F7']);
  assert.equal(format.checksum.type, 'none');
});

test('Waldorf: the device ID after the model ID, a data block by name, a table over a page break, a disagreement kept', () => {
  const format = readMessageFormat([
    page(3, [
      'So the full format of a SNDR Dump is:',
      'F0h, 3Eh, 13h, DEV, 00h, BB, NN, CHK, F7',
      'Index Label Value   Description',
      '0   EXC   F0h   Marks Start of SysEx',
      '1   IDW   3Eh   Waldorf Music ID',
      '2   IDE   13h   Blofeld ID',
      '3   DEV   Device ID',
      '4   IDM   00h   here SNDR (Sound request)',
      '5   BB   see above   Location',
      '6   NN   see above   Location',
      '8   EOX   F7h   End of SysEx',
      'Note that the checksum is omitted here.',
      'So the actual Format is:',
      'F0h, 3Eh, 13h, DEV, 20h, LL, HH, PP, XX, F7h',
      'Index Label Value   Description',
      '0   EXC   F0h   Marks Start of SysEx',
      '1   IDW   3Eh   Waldorf Music ID',
    ].join('\n')),
    page(4, [
      '2   IDE   13h   Blofeld ID',
      '3   DEV   Device ID',
      '4   IDM   20h   here SNDP (Sound Parameter change)',
      '5   LL   see above   Location',
      '6   HH   see above   Parameter index high byte',
      '7   PP   see above   Parameter index low byte',
      '8   XX   see 3.1   New Parameter value',
      '9   EOX   F7h   End of Exclusive',
      'So the full format of a SNDD Dump is:',
      'F0h, 3Eh, 13h, DEV, 10h, BB, NN, --SDATA--, CHK, F7h',
      '390   CHK   SDATA & 7Fh   Checksum',
    ].join('\n')),
  ]);
  assert.deepEqual(format.modelId.bytes, [0x13]);
  const request = shape(format, 0x00);
  assert.deepEqual(request.template, ['F0', '3E', '$modelId', '$deviceId', '00', '$slot', 'F7']);
  assert.equal(request.request, true);
  // The format line prints a checksum the table leaves out; which one the synth wants is its to say.
  assert.deepEqual(request.differs.template.slice(-2), ['$checksum', 'F7']);
  assert.deepEqual(shape(format, 0x20).template, ['F0', '3E', '$modelId', '$deviceId', '20', '$slot', '$address', '$encodedValue', 'F7']);
  assert.deepEqual(shape(format, 0x10).template, ['F0', '3E', '$modelId', '$deviceId', '10', '$bb', '$nn', '$encodedValue', '$checksum', 'F7']);
  assert.equal(format.checksum.type, 'sum-7bit');
});

test('Sequential: binary with letters in nibbles (0vvv vvvv), a packed data block', () => {
  const format = readMessageFormat([page(49, [
    'Program Data Dump',
    'Status   Description',
    '1111 0000   System Exclusive (SysEx)',
    '0000 0001   DSI ID',
    '0010 0101   Mopho ID',
    '0000 0010   Program Data',
    '0000 00vv   Bank Number, 0 - 2',
    '0vvv vvvv   Program Number, 0 - 127',
    '0vvv vvvv   256 bytes expanded to 293 MIDI bytes in "packed MS bit" format (see',
    'page 44.)',
    '1111 0111   End of Exclusive (EOX)',
    'Request Program Edit Buffer Dump',
    'Status   Description',
    '1111 0000   System Exclusive (SysEx)',
    '0000 0001   DSI ID',
    '0010 0101   Mopho ID',
    '0000 0110   Request Program Edit Buffer Transmit',
    '1111 0111   End of Exclusive (EOX)',
  ].join('\n'))]);
  assert.deepEqual(shape(format, 0x02).template, ['F0', '01', '$modelId', '02', '$bank', '$program', '$encodedValue', 'F7']);
  // A table with nothing to fill in is a diagram, not an example.
  assert.deepEqual(shape(format, 0x06).template, ['F0', '01', '$modelId', '06', 'F7']);
  assert.equal(shape(format, 0x06).request, true);
  assert.equal(format.examples.length, 0);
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

// --- Into a profile ---------------------------------------------------------------------------------

const library = JSON.parse(fs.readFileSync(path.resolve(here, '../src/CE_Application/generated/dpd/dpdLibrary.json'), 'utf8'));
const d50 = () => readMessageFormat([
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

test('a manual\'s format goes into a new profile as unconfirmed shapes that cite their page, and builds its example', () => {
  const format = d50();
  assert.deepEqual(format.shapes.map((s) => s.id), ['dt1', 'rq1']);
  const plain = newProfileModel(library, { id: 'roland.d50', name: 'D-50' });
  const merged = resolveModel(plain, library);
  const out = formatToModel(plain, merged, format, { chosen: ['dt1', 'rq1'], source: { file: 'D-50.pdf', title: 'D-50 Owner\'s Manual' } });
  assert.equal(out.ok, true, out.errors.join('; '));
  assert.equal(out.added, 2);
  assert.equal(out.model.manufacturerId, '41');
  assert.equal(out.model.modelId, '14');
  const dt1 = out.model.messageShapes.find((s) => s.id === 'dt1');
  assert.deepEqual(dt1.checksum, { type: 'roland-7bit', from: '$address', to: '$encodedValue' });
  assert.equal(dt1.provenance.source, 'imported');
  assert.equal(dt1.provenance.verifiedOnHardware, null);
  const doc = out.model.sources[dt1.source.doc];
  assert.equal(doc.file, 'D-50.pdf');
  assert.match(doc.notes, /page 108/);
  assert.equal(dt1.source.page, 108);
  assert.deepEqual(out.model.messageShapes.find((s) => s.id === 'rq1').checksum, { type: 'roland-7bit', from: '$address', to: '$size' });
  // The shape, filled as the engine fills it, is the manual's own example byte for byte.
  const values = { $deviceId: ['00'], $modelId: ['14'], $address: ['00', '00', '00'], $encodedValue: ['18'] };
  const parts = dt1.template.map((t) => values[t] ?? [t]);
  const range = parts.slice(dt1.template.indexOf(dt1.checksum.from), dt1.template.indexOf(dt1.checksum.to) + 1).flat().map((b) => parseInt(b, 16));
  const sum = computeChecksum(dt1.checksum.type, range).toString(16).toUpperCase().padStart(2, '0');
  assert.equal(parts.flat().map((t) => (t === '$checksum' ? sum : t)).join(' '), 'F0 41 00 14 12 00 00 00 18 68 F7');
  // The resolved profile has them, and the file still validates against the schema's enums.
  assert.equal(resolveModel(out.model, library).messageShapes.length, 2);
  assert.equal(validateProfile(out.model).ok, true);
});

test('what a profile already has is left as it is: a shape built the same, and an ID it has', () => {
  // The repository's GAIA profile writes its model ID out in each shape; the manual's $modelId is the same message.
  const gaia = legacyToDpd(JSON.parse(fs.readFileSync(path.resolve(here, '../../profiles/test/roland-gaia.ceditor-device.json'), 'utf8'))).model;
  const format = readMessageFormat([page(4, [
    'Data Set 1 DT1 (12H)',
    'F0H 41H dev 00H 00H 41H 12H aaH bbH ccH ddH eeH ... ffH sum F7H',
    'Request Data 1 RQ1 (11H)',
    'F0H 41H dev 00H 00H 41H 11H aaH bbH ccH ddH ssH ttH uuH vvH sum F7H',
    'Model ID 00H 00H 41H',
  ].join('\n'))]);
  const plan = formatPlan(resolveModel(gaia, library), format);
  assert.deepEqual(plan.shapes.map((p) => [p.shape.id, p.status, p.with]), [['dt1', 'same', 'dt1'], ['rq1', 'same', 'rq1']]);
  const out = formatToModel(gaia, resolveModel(gaia, library), format, { chosen: ['dt1', 'rq1'] });
  assert.equal(out.added, 0);
  assert.equal(out.same, 2);
  // A device ID the profile has is never changed, whatever the manual says.
  const changed = formatPlan({ deviceId: '7F', messageShapes: [] }, { ...format, shapes: [], modelId: null });
  assert.equal(changed.ids.deviceId.value, null);
  const korg = readMessageFormat([page(1, [
    'EXCLUSIVE HEADER',
    '| F0,42,3g,58    | EXCLUSIVE HEADER   |',
    '| 0100 0000 (40) | CURRENT PROGRAM DATA DUMP |',
    '| 0vvv vvvv (vv) | Data               |',
    '| 1111 0111 (F7) | EOX                |',
  ].join('\n'))]);
  const kept = formatToModel({ id: 'k', name: 'K', deviceId: '31', parameters: [] }, { deviceId: '31', messageShapes: [] }, korg, { chosen: korg.shapes.map((s) => s.id) });
  assert.equal(kept.model.deviceId, '31');
  assert.equal(kept.kept, 1);
});

test('a Yamaha device byte: the parameter change\'s is the default, a request\'s high digit is written out', () => {
  const format = readMessageFormat([page(53, [
    'Bulk Dump        F0H 43H 0nH 7FH 17H bhH blH ahH amH alH ddH ... ccH F7H',
    'Parameter Change F0H 43H 1nH 7FH 17H ahH amH alH ddH F7H',
    'Dump Request     F0H 43H 2nH 7FH 17H ahH amH alH F7H',
    'bh,bl: Byte Count   ah,am,al: Address   cc: Check sum',
    'The check sum is the value that results in a value of 0 for the lower 7 bits when the Byte Count, Address, Data and Check sum are added.',
  ].join('\n'))]);
  const plan = formatPlan({ messageShapes: [] }, format);
  assert.equal(plan.ids.deviceId.value, '10');
  const byKind = Object.fromEntries(plan.shapes.map((p) => [p.template[2], p.shape]));
  assert.ok(byKind.$deviceId, 'the parameter change keeps $deviceId');
  assert.ok(byKind['00'] && byKind['20'], 'the dump and the request write their device byte out');
  assert.deepEqual(shapeChecksum(byKind['00'], format.checksum), { type: 'roland-7bit', from: '$size', to: '$encodedValue' });
});
