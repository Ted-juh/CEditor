// formatCheck.js checks a profile's message format on the synth: a request built from the
// profile's shapes, the answer read against them, the checksum checked and, where wrong, fitted
// again from the message. A stand-in synth answers here, as the Designer's port would.

import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { writable } from 'svelte/store';
import {
  askSynth, buildMessage, confirmShapes, hexOf, readMessage, requestNeeds, requestShapes, requestTrials,
} from '../src/CE_Application/utils/formatCheck.js';
import { legacyToDpd } from '../src/CE_Application/generated/dpd/from-legacy-core.mjs';
import { resolveModel } from '../src/CE_Application/generated/dpd/resolve.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const bytes = (hex) => hex.split(/\s+/).map((h) => parseInt(h, 16));

const d50 = () => ({
  manufacturerId: '41', modelId: '14', deviceId: '10',
  messageShapes: [
    { id: 'dt1', kind: 'sysex', template: ['F0', '41', '$deviceId', '$modelId', '12', '$address', '$encodedValue', '$checksum', 'F7'], checksum: { type: 'roland-7bit', from: '$address', to: '$encodedValue' }, provenance: { source: 'imported', verifiedOnHardware: null, confirmations: 0 } },
    { id: 'rq1', kind: 'sysex', template: ['F0', '41', '$deviceId', '$modelId', '11', '$address', '$size', '$checksum', 'F7'], checksum: { type: 'roland-7bit', from: '$address', to: '$size' }, provenance: { source: 'imported', verifiedOnHardware: null, confirmations: 0 } },
  ],
});

test('a request is built from its shape, its checksum over the range the shape names', () => {
  const model = d50();
  const [rq1] = requestShapes(model);
  assert.equal(rq1.id, 'rq1');
  assert.deepEqual(requestNeeds(rq1), { address: true, size: true, slot: false, bank: false });
  // The D-50 manual's own example, built from the DT1 shape.
  assert.equal(hexOf(buildMessage(model.messageShapes[0], model, { deviceId: 0, address: [0, 0, 0], data: [0x18] }).bytes), 'F0 41 00 14 12 00 00 00 18 68 F7');
  assert.equal(buildMessage(rq1, model, { address: [0, 0, 0] }).missing, '$size');
  // The profile's device ID first, then those synths answer to by default.
  assert.deepEqual(requestTrials(rq1, model, { address: [0, 0, 0], size: [0, 0, 1] }).map((t) => t.deviceId), [0x10, 0x7f, 0x00]);
  assert.equal(requestTrials(rq1, model, { address: [0, 0, 0], size: [0, 0, 1] }, { deviceId: 0x11 })[0].deviceId, 0x11);
});

test('an answer is read against the shapes: the one it fits, its device byte, its checksum', () => {
  const model = d50();
  const answer = readMessage(model, bytes('F0 41 10 14 12 00 00 00 18 68 F7'), { width: 3 });
  assert.equal(answer.match.shape.id, 'dt1');
  assert.equal(answer.match.deviceId, 0x10);
  assert.equal(answer.match.checksum, 'ok');
  // Not the maker's at all, and the maker's in a shape the profile lacks (the model ID misread).
  assert.deepEqual([readMessage(model, bytes('F0 7E 10 06 02 41 F7')).match, readMessage(model, bytes('F0 7E 10 06 02 41 F7')).manufacturer], [null, false]);
  const other = readMessage(model, bytes('F0 41 10 15 12 00 00 00 18 68 F7'), { width: 3 });
  assert.deepEqual([other.match, other.manufacturer], [null, true]);
});

test('a checksum the manual described wrongly is fitted again from the synth\'s message, and put right when kept', () => {
  const model = d50();
  // The synth sums its address and data (low 7 bits) rather than taking Roland's complement.
  const sum = (0x01 + 0x02 + 0x03 + 0x55) & 0x7f;
  const reading = readMessage(model, [...bytes('F0 41 10 14 12 01 02 03 55'), sum, 0xf7], { width: 3 });
  assert.equal(reading.match.shape.id, 'dt1');
  assert.equal(reading.match.checksum, 'wrong');
  assert.deepEqual(reading.match.fits, [{ type: 'sum-7bit', from: '$address' }]);
  const next = confirmShapes(model, [{ id: 'dt1', fix: reading.match.fits[0] }, { id: 'rq1' }, { id: 'not-here' }]);
  assert.deepEqual(next.messageShapes[0].checksum, { type: 'sum-7bit', from: '$address', to: '$encodedValue' });
  assert.equal(next.messageShapes[0].provenance.verifiedOnHardware, true);
  assert.equal(next.messageShapes[0].provenance.confirmations, 1);
  assert.equal(next.messageShapes[1].provenance.verifiedOnHardware, true);
  assert.equal(model.messageShapes[0].provenance.verifiedOnHardware, null, 'the model passed in is left as it was');
});

test('shapes without addresses: Korg\'s fixed requests, a Waldorf slot, a fixed byte between address and value', () => {
  const korg = { manufacturerId: '42', modelId: '58', deviceId: '30', messageShapes: [
    { id: 'program-dump-request', kind: 'sysex', template: ['F0', '42', '$deviceId', '$modelId', '10', 'F7'] },
    { id: 'program-dump', kind: 'sysex', template: ['F0', '42', '$deviceId', '$modelId', '40', '$encodedValue', 'F7'] },
  ] };
  assert.equal(hexOf(requestTrials(korg.messageShapes[0], korg)[0].bytes), 'F0 42 30 58 10 F7');
  assert.equal(readMessage(korg, bytes('F0 42 30 58 40 01 02 03 F7')).match.shape.id, 'program-dump');
  assert.equal(readMessage(korg, bytes('F0 42 30 58 40 01 02 03 F7')).match.checksum, null);
  const blofeld = { manufacturerId: '3E', modelId: '13', messageShapes: [
    { id: 'sndr', kind: 'sysex', template: ['F0', '3E', '$modelId', '$deviceId', '00', '$slot', 'F7'] },
  ] };
  assert.deepEqual(requestNeeds(blofeld.messageShapes[0]).slot, true);
  assert.equal(hexOf(requestTrials(blofeld.messageShapes[0], blofeld, { slot: 5 })[0].bytes), 'F0 3E 13 7F 00 05 F7');
  const kingkorg = { modelId: '18', messageShapes: [
    { id: 'pc', kind: 'sysex', template: ['F0', '42', '$deviceId', '00', '01', '$modelId', '41', '$address', '00', '$encodedValue', '00', '00', 'F7'] },
  ] };
  const pc = readMessage(kingkorg, bytes('F0 42 30 00 01 18 41 02 05 00 22 00 00 F7'), { width: 2 });
  assert.deepEqual(pc.match.parts.filter((p) => p.token.startsWith('$')).map((p) => [p.token, p.start, p.length]), [['$deviceId', 2, 1], ['$modelId', 5, 1], ['$address', 7, 2], ['$encodedValue', 10, 1]]);
});

test('the synth is asked with each device ID in turn until it answers, and only its own messages count', async () => {
  const model = d50();
  const inbound = writable({ hex: 'F0 41 10 14 12 00 00 00 01 7F F7', deviceRole: 'mainSynth' });
  const sent = [];
  const timers = [];
  // A synth set to device 7F: it answers only the second request, and another synth chatters first.
  const send = (hex) => {
    sent.push(hex);
    if (hex.startsWith('F0 41 7F')) {
      inbound.set({ hex: 'F0 41 10 14 12 00 00 00 18 68 F7', deviceRole: 'otherSynth' });
      inbound.set({ hex: 'B0 07 64', deviceRole: 'mainSynth' });
      inbound.set({ hex: 'F0 41 7F 14 12 00 00 00 18 68 F7', deviceRole: 'mainSynth' });
    }
    return true;
  };
  const trials = requestTrials(model.messageShapes[1], model, { address: [0, 0, 0], size: [0, 0, 1] });
  const got = await askSynth(trials, {
    send, inbound, accept: (m) => m.deviceRole === 'mainSynth',
    setTimer: (fn) => { timers.push(fn); queueMicrotask(() => timers.shift()?.()); return 1; }, clearTimer: () => { timers.length = 0; },
  });
  assert.equal(got.trial.deviceId, 0x7f);
  assert.equal(hexOf(got.bytes), 'F0 41 7F 14 12 00 00 00 18 68 F7');
  assert.equal(sent.length, 2);
  const none = await askSynth(trials, { send: () => true, inbound: writable(null), setTimer: (fn) => { queueMicrotask(fn); return 1; }, clearTimer: () => {} });
  assert.equal(none.trial, null);
  assert.equal((await askSynth(trials, { send: () => false, inbound: writable(null) })).unsent, true);
});

// Every SysEx shape of a sample of the repository's profiles, from each maker's way of building one,
// built and read back: it must come back as itself (or one built byte for byte the same), checksum right.
test('the repository\'s profiles: each SysEx shape built and read back as itself', () => {
  const library = JSON.parse(fs.readFileSync(path.resolve(here, '../src/CE_Application/generated/dpd/dpdLibrary.json'), 'utf8'));
  const files = ['roland-gaia.ceditor-device.json', 'roland-jd-xi.ceditor-device.json', 'yamaha-modx-m.ceditor-device.json', 'korg-kingkorg.ceditor-device.json',
    'korg-kronos-global.ceditor-device.json', 'waldorf-blofeld.ceditor-device.json', 'moog-matriarch.ceditor-device.json', 'sequential-prophet-6.ceditor-device.json'];
  let checked = 0;
  for (const file of files) {
    const model = resolveModel(legacyToDpd(JSON.parse(fs.readFileSync(path.resolve(here, `../../profiles/test/${file}`), 'utf8'))).model, library);
    const values = { deviceId: 0x10, address: [1, 2, 3], size: [0, 0, 2], data: [0x40, 0x33], slot: 3, bank: 1 };
    for (const shape of (model.messageShapes ?? []).filter((s) => s.kind === 'sysex')) {
      const built = buildMessage(shape, model, values);
      assert.ok(built.bytes, `${file} ${shape.id} builds`);
      const reading = readMessage(model, built.bytes, { width: 3 });
      assert.ok(reading.match, `${file} ${shape.id} read back`);
      assert.equal(hexOf(buildMessage(reading.match.shape, model, values).bytes), hexOf(built.bytes), `${file} ${shape.id} read as ${reading.match.shape.id}`);
      assert.notEqual(reading.match.checksum, 'wrong', `${file} ${shape.id} checksum`);
      checked += 1;
    }
  }
  assert.ok(checked >= 12, `${checked} shapes checked`);
});

test('a request by bank and program asks for both, and is built with them', () => {
  const shape = { id: 'request-program', kind: 'sysex', template: ['F0', '01', '$modelId', '05', '$bank', '$program', 'F7'] };
  assert.deepEqual(requestNeeds(shape), { address: false, size: false, slot: true, bank: true });
  const built = buildMessage(shape, { modelId: '25' }, { bank: 2, slot: 44 });
  assert.deepEqual(built.bytes, [0xf0, 0x01, 0x25, 0x05, 0x02, 0x2c, 0xf7]);
});
