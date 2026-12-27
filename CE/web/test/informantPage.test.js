// INFOrmant's page (Modus Operandi plan, step 3): the MIDI decoder, the list, and the page's
// separation from CONspire's editor code.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import {
  appendBatch, describeMidi, filterRows, formatTime, noteName, parseHex, ROW_LIMIT,
} from '../src/Informant/midiDescribe.js';
import { identityReply, currentPatchRequest } from '../src/Informant/interrogate.js';
import { chosenOutput, outputStatus, portKey, tickMessage } from '../src/Informant/ports.js';
import { readInformantLicences } from '../vite.informant.config.js';
import { EMBEDDED_PAGES } from '../scripts/embed-web.mjs';

const web = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const pageFolder = path.join(web, 'src/Informant');

test('notes are named with middle C as C3', () => {
  assert.equal(noteName(60), 'C3');
  assert.equal(noteName(61), 'C#3');
  assert.equal(noteName(0), 'C-2');
  assert.equal(noteName(127), 'G8');
});

test('channel messages are named, with the channel counted from 1', () => {
  assert.deepEqual(describeMidi([0x90, 60, 100]), { kind: 'Note On', channel: 1, detail: 'C3 (60), velocity 100' });
  assert.deepEqual(describeMidi([0x9f, 60, 0]), { kind: 'Note Off', channel: 16, detail: 'C3 (60), velocity 0' });
  assert.equal(describeMidi([0x83, 64, 40]).kind, 'Note Off');
  assert.equal(describeMidi([0xb0, 74, 90]).detail, 'CC 74 Cutoff = 90');
  assert.equal(describeMidi([0xb0, 3, 9]).detail, 'CC 3 = 9');
  assert.equal(describeMidi([0xc2, 0]).detail, 'program 1 (0)');
  assert.equal(describeMidi([0xc2, 0]).channel, 3);
  assert.equal(describeMidi([0xd0, 77]).kind, 'Channel Pressure');
  assert.equal(describeMidi([0xa0, 60, 5]).kind, 'Poly Pressure');
});

test('pitch bend reads from the centre', () => {
  assert.equal(describeMidi([0xe0, 0x00, 0x40]).detail, '0');
  assert.equal(describeMidi([0xe0, 0x7f, 0x7f]).detail, '+8191');
  assert.equal(describeMidi([0xe0, 0x00, 0x00]).detail, '-8192');
});

test('a SysEx names its maker and its real length, also when the program cut it', () => {
  assert.equal(describeMidi([0xf0, 0x41, 0x10, 0x42, 0x12, 0xf7]).detail, 'Roland, 6 bytes');
  assert.equal(describeMidi([0xf0, 0x00, 0x20, 0x29, 0x02, 0xf7]).detail, 'Novation, 6 bytes');
  assert.equal(describeMidi([0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7]).detail, 'Universal (non-real-time), 6 bytes');
  assert.equal(describeMidi([0xf0, 0x55, 0xf7]).detail, 'maker 55, 3 bytes');
  assert.equal(describeMidi([0xf0, 0x41, 0x10], 4000).detail, 'Roland, 4000 bytes');
  assert.match(describeMidi([0xf0, 0x41, 0x10]).detail, /no F7/);
});

test('system messages are named', () => {
  assert.equal(describeMidi([0xf8]).kind, 'Clock');
  assert.equal(describeMidi([0xfe]).kind, 'Active Sensing');
  assert.equal(describeMidi([0xfa]).kind, 'Start');
  assert.equal(describeMidi([0xf2, 0x10, 0x01]).detail, '144 sixteenths');
  assert.equal(describeMidi([0xf9]).kind, 'System F9');
  assert.equal(describeMidi([0x40, 0x10]).kind, 'Data (no status)');
  assert.equal(describeMidi([]).kind, 'Empty');
});

test('the hex the program sends is read back to bytes', () => {
  assert.deepEqual(parseHex('90 3C 64'), [0x90, 0x3c, 0x64]);
  assert.deepEqual(parseHex(' f0  7e zz f7 '), [0xf0, 0x7e, 0xf7]);
  assert.deepEqual(parseHex(undefined), []);
});

test('a batch becomes numbered rows, with the port named, and the list keeps the newest', () => {
  const batch = {
    messages: [
      { port: 2, t: 1500.25, hex: '90 3C 64', length: 3 },
      { port: 9, t: 1501, hex: 'F0 41 10', length: 900 },
    ],
    dropped: 0,
  };
  const { rows, nextNumber } = appendBatch([], batch, 1, { 2: 'Fantom-6' });
  assert.equal(nextNumber, 3);
  assert.equal(rows[0].portName, 'Fantom-6');
  assert.equal(rows[0].kind, 'Note On');
  assert.equal(rows[1].portName, 'port 9');
  assert.equal(rows[1].length, 900);
  assert.equal(rows[1].detail, 'Roland, 900 bytes');

  const same = [];
  assert.equal(appendBatch(same, { messages: [] }, 5).rows, same);

  const many = { messages: Array.from({ length: ROW_LIMIT + 10 }, (_, i) => ({ port: 1, t: i, hex: 'F8', length: 1 })) };
  const capped = appendBatch([], many, 1);
  assert.equal(capped.rows.length, ROW_LIMIT);
  assert.equal(capped.rows[0].number, 11);
});

test('the find box matches words and bytes in any case', () => {
  const { rows } = appendBatch([], {
    messages: [
      { port: 1, t: 0, hex: '90 3C 64', length: 3 },
      { port: 1, t: 1, hex: 'B0 4A 10', length: 3 },
      { port: 1, t: 2, hex: 'F0 41 F7', length: 3 },
    ],
  }, 1, { 1: 'Fantom' });
  assert.equal(filterRows(rows, '').length, 3);
  assert.equal(filterRows(rows, 'cutoff').length, 1);
  assert.equal(filterRows(rows, 'f0 41').length, 1);
  assert.equal(filterRows(rows, 'NOTE').length, 1);
  assert.equal(filterRows(rows, 'fantom').length, 3);
});

test('times show seconds to the millisecond', () => {
  assert.equal(formatTime(12345.6), '12.346 s');
  assert.equal(formatTime(-4), '0.000 s');
  assert.equal(formatTime('x'), '0.000 s');
});

// The editor's own reading of incoming MIDI, which the page uses to name what a synth sends (plan
// step 8.2), and the namer over it that CONspire's MIDI tab shares (step 8.3). These and nothing
// else of the editor's; and they in turn import only each other.
const SHARED_READERS = [
  '../shared/profileNames.js',
  '../shared/midiMonitorList.js',
  '../CE_Application/utils/inboundParameterIndex.js',
  '../CE_Application/utils/inboundNrpn.js',
  '../CE_Application/utils/nrpn.js',
  '../CE_Application/utils/midiNoteInput.js',
  '../CE_Application/stores/deviceProfileLocalEngine.js',
];
const SHARED_SUPPORT = [
  'src/CE_Application/stores/deviceConstants.js',
  'src/CE_Application/utils/checksums.js',
];
// Import statements, not the word in a comment: an `import` at the start of a line, up to its `from`.
const importsOf = (file) => [...readFileSync(file, 'utf8')
  .matchAll(/^\s*import\s+(?:[^;'"]*?\sfrom\s+)?['"]([^'"]+)['"]/gm)].map((m) => m[1]);

test("the page imports only its own files, svelte, its licences and the editor's MIDI readers", () => {
  const files = readdirSync(pageFolder).filter((f) => /\.(js|svelte)$/.test(f));
  assert.ok(files.includes('Informant.svelte') && files.includes('main.js'));
  for (const file of files) {
    for (const source of importsOf(path.join(pageFolder, file))) {
      const allowed = source === 'svelte' || source === 'virtual:informant-licences'
        || (/^\.\/[^/]+$/.test(source) && files.includes(source.slice(2)))
        || SHARED_READERS.includes(source);
      assert.ok(allowed, `${file} imports ${source}`);
    }
  }
});

test("the editor's MIDI readers the page uses import none of the editor's stores, bridge or views", () => {
  const allowed = new Set([...SHARED_READERS.map((s) => path.resolve(pageFolder, s)), ...SHARED_SUPPORT.map((s) => path.join(web, s))]);
  const seen = new Set();
  const visit = (file) => {
    if (seen.has(file)) return;
    seen.add(file);
    assert.ok(allowed.has(file), `${path.relative(web, file)} is reached from INFOrmant's page`);
    for (const source of importsOf(file)) {
      assert.ok(source.startsWith('.'), `${path.relative(web, file)} imports the package ${source}`);
      visit(path.resolve(path.dirname(file), source));
    }
  };
  for (const reader of SHARED_READERS) visit(path.resolve(pageFolder, reader));
  assert.equal(seen.size, allowed.size, 'every listed file is reached, so the list says what is shared');
});

test('the licences are read from the vendored libraries, whole', () => {
  const licences = readInformantLicences();
  assert.deepEqual(licences.map((l) => l.name), ['choc', 'libremidi', 'WebView2Loader']);
  assert.match(licences[0].text, /ISC|Permission to use, copy, modify/);
  assert.match(licences[1].text, /RtMidi/);
  assert.match(licences[2].text, /^Microsoft WebView2Loader\.dll redistributable file license:/);
  assert.match(licences[2].text, /POSSIBILITY OF SUCH DAMAGE\.$/);
  assert.ok(licences[2].text.length < 4000, 'only the licence, not the DLL beside it');
});

test("INFOrmant is not one of CONspire's pages", () => {
  assert.ok(!EMBEDDED_PAGES.includes('informant.html'));
  assert.doesNotMatch(readFileSync(path.join(web, 'vite.config.js'), 'utf8'), /informant/i);
});

test('two inputs with the same names are two rows', () => {
  const a = { displayName: 'out', portName: 'out', deviceName: 'Sequencer', handle: '8388608' };
  const b = { displayName: 'out', portName: 'out', deviceName: 'Sequencer', handle: '8454144' };
  assert.notEqual(portKey(a), portKey(b));
  const absent = { displayName: 'out', portName: 'out', deviceName: 'Sequencer', handle: '' };
  const otherClient = { ...absent, deviceName: 'Arpeggiator' };
  assert.notEqual(portKey(absent), portKey(otherClient));
  assert.notEqual(portKey(absent), portKey(a));
});

test('a tick on a port that has gone says so at the top; a row\'s own error stays on its row', () => {
  const gone = '"Fantom-6: Fantom-6 MIDI 1" is no longer there, so nothing was opened.';
  assert.equal(tickMessage({ error: gone, ports: [{ handle: '30', error: '' }] }), gone);
  const busy = 'Another program is using it.';
  assert.equal(tickMessage({ error: busy, ports: [{ handle: '30', error: busy }] }), '');
  assert.equal(tickMessage({ error: '', ports: [] }), '');
});

test('"Look again" asks the program to reconcile, which retries ticked inputs that did not open', () => {
  const page = readFileSync(path.join(pageFolder, 'Informant.svelte'), 'utf8');
  assert.match(page, /async function refresh\(\) \{[^}]*call\('refresh'\)/);
  assert.match(page, /onclick=\{refresh\}>Look again</);
  const program = readFileSync(path.join(web, '..', 'informant', 'src', 'Main.cpp'), 'utf8');
  assert.match(program, /if \(command == "refresh"\)\s*\{\s*inputs->reconcile\(\);/);
});

test('the output picker says whether the output is open, waited for, or why not', () => {
  assert.equal(chosenOutput({ outputs: [{ handle: 'a', chosen: false }, { handle: 'b', chosen: true }] }).handle, 'b');
  assert.equal(chosenOutput({ outputs: [] }), null);
  assert.equal(chosenOutput(null), null);
  assert.equal(outputStatus(null).ok, false);
  assert.match(outputStatus(null).text, /Nothing is sent/);
  assert.deepEqual(outputStatus({ open: true, present: true }), { text: 'open', ok: true });
  assert.equal(outputStatus({ open: false, present: false }).text, 'not connected; opens when it is');
  const busy = 'Another program is using it.';
  assert.deepEqual(outputStatus({ open: false, present: true, error: busy }), { text: busy, ok: false, error: true });
});

test('the page asks the program for the output, thru and send by the names Main.cpp answers to', () => {
  const panel = readFileSync(path.join(pageFolder, 'OutputPanel.svelte'), 'utf8');
  const page = readFileSync(path.join(pageFolder, 'Informant.svelte'), 'utf8');
  const program = readFileSync(path.join(web, '..', 'informant', 'src', 'Main.cpp'), 'utf8');
  const bridge = readFileSync(path.join(pageFolder, 'bridge.js'), 'utf8');
  assert.match(panel, /await playTestNote\(\)/);
  assert.match(bridge, /tracked\('testNote'/);
  assert.match(program, /command == "testNote"/);
  assert.match(panel, /call\('setOutput'/);
  assert.match(program, /command == "setOutput"/);
  assert.match(page, /call\('setThru'/);
  assert.match(program, /command == "setThru"/);
  assert.match(program, /addMember \("warning", loopWarning\(\)\)/);
  for (const field of ['"outputs"', '"thru"', '"thruSent"', '"thruFailed"', '"thruDropped"', '"sendError"', '"chosen"'])
    assert.ok(program.includes(field), `the program's state carries ${field}`);
});

test('identity replies use one or three manufacturer bytes and 7-bit family and model pairs', () => {
  const reply = hex => identityReply({ hex, length: hex.split(' ').length });
  // GAIA's profile test vector, then minilogue xd and A6 Andromeda profile IDs with example revisions.
  assert.deepEqual(reply('F0 7E 10 06 02 41 41 02 00 00 00 03 00 00 F7'),
    { maker: 'Roland', device: 16, family: 321, model: 0, version: '0.3.0.0' });
  assert.deepEqual(reply('F0 7E 00 06 02 42 51 01 00 00 01 02 03 04 F7'),
    { maker: 'Korg', device: 0, family: 209, model: 0, version: '1.2.3.4' });
  assert.deepEqual(reply('F0 7E 01 06 02 00 00 0E 1D 00 00 00 01 00 00 00 F7'),
    { maker: 'Alesis', device: 1, family: 29, model: 0, version: '1.0.0.0' });
  assert.equal(reply('F0 7E 10 06 02 41 41 02 01 02 00 03 00 00 F7').model, 257);
  for (const bad of ['F0 7E 7F 06 01 F7', 'F0 7E 10 06 02 00 41 02 00 00 00 03 00 00 F7',
    'F0 7E 10 06 02 41 41 02 00 FF 00 03 00 00 F7', 'F0 7E 10 06 02 41 41 02 00 00 00 03 00 00 00'])
    assert.equal(reply(bad), null);
});

test('a current patch request uses the loaded profile and excludes ambiguous or incomplete requests', () => {
  const file = path.resolve(web, '../profiles/test/korg-minilogue-xd.mo-device.json');
  const profile = JSON.parse(readFileSync(file, 'utf8'));
  assert.deepEqual(currentPatchRequest(profile), {
    bytes: [240, 66, 48, 0, 1, 81, 16, 247], deviceId: 48, fromReply: false,
  });
  const patch = profile.requests.find(r => r.id === 'requestCurrentProgram');
  const fixed = { ...patch, template: patch.template.map(t => t === '$deviceId' ? '30' : t) };
  assert.deepEqual(currentPatchRequest({ ...profile, requests: [fixed] }, 3), {
    bytes: [240, 66, 48, 0, 1, 81, 16, 247], deviceId: null, fromReply: false,
  });
  for (const requests of [[], [patch, patch], [{ ...patch, id: 'requestProgram' }],
    [{ ...patch, template: ['F0', '42', '$unknown', 'F7'] }], [{ ...patch, template: ['F0', '42', '10'] }],
    [{ ...patch, response: { kind: 'bulkDump', collectionId: 'bank' } }]])
    assert.equal(currentPatchRequest({ ...profile, requests }), null);
});

test('DeepMind uses the replying device only for that request and validates the override', () => {
  const file = path.resolve(web, '../profiles/test/behringer-deepmind-12.mo-device.json');
  const profile = JSON.parse(readFileSync(file, 'utf8'));
  const expected = (deviceId, fromReply) => ({ bytes: [240, 0, 32, 50, 32, deviceId, 3, 247], deviceId, fromReply });
  assert.deepEqual(currentPatchRequest(profile, 3), expected(3, true));
  assert.deepEqual(currentPatchRequest(profile, 0), expected(0, true));
  assert.deepEqual(currentPatchRequest(profile), expected(0, false));
  assert.deepEqual(currentPatchRequest(profile, null), expected(0, false));
  assert.equal(currentPatchRequest(profile, 128), null);
  assert.equal(profile.variables.deviceId, 0);
});
