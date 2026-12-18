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
  askSynth, buildMessage, confirmShapes, fixShape, hexOf, keepRoundTrip, nearestShape, otherValue, readMessage, requestNeeds,
  requestShapes, requestTrials, roundTrip, roundTripParameters,
  keepPacking, packingProof,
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

test('a message near a shape says which byte the manual got wrong, and the synth\'s byte puts it right', () => {
  // The manual's model ID misread as 15: the synth sends 14.
  const misread = { ...d50(), modelId: '15' };
  const sent = bytes('F0 41 10 14 12 00 00 00 18 68 F7');
  assert.equal(readMessage(misread, sent, { width: 3 }).match, null);
  const near = nearestShape(misread, sent, { width: 3 });
  assert.equal(near.match.shape.id, 'dt1');
  assert.deepEqual(near.diffs.map((d) => [d.token, hexOf(d.expected), hexOf(d.got)]), [['$modelId', '15', '14']]);
  assert.equal(near.checksum, 'ok');
  const fixed = fixShape(misread, misread, near);
  assert.equal(fixed.modelId, '14');
  assert.equal(readMessage(fixed, sent, { width: 3 }).match.shape.id, 'dt1');

  // A command byte misread: 13 for DT1's 12. The shape is corrected, and says what the manual had.
  const command = d50();
  command.messageShapes[0].template = ['F0 41', '$deviceId', '$modelId', '13', '$address', '$encodedValue', '$checksum', 'F7'];
  const near2 = nearestShape(command, sent, { width: 3 });
  assert.deepEqual(near2.diffs.map((d) => [d.token, d.index, hexOf(d.got)]), [['13', 4, '12']]);
  const fixed2 = fixShape(command, command, near2);
  assert.deepEqual(fixed2.messageShapes[0].template, ['F0 41', '$deviceId', '$modelId', '12', '$address', '$encodedValue', '$checksum', 'F7']);
  assert.match(fixed2.messageShapes[0].provenance.corrected, /13 as 12/);
  assert.equal(readMessage(fixed2, sent, { width: 3 }).match.checksum, 'ok');
  assert.equal(command.messageShapes[0].template[3], '13', 'the model passed in is left as it was');

  // A shape the profile inherits: copied in with the family's others, since own shapes replace them.
  const own = { manufacturerId: '41', modelId: '14', deviceId: '10' };
  const fixed3 = fixShape(own, command, near2);
  assert.deepEqual(fixed3.messageShapes.map((s) => s.id), ['dt1', 'rq1']);
  assert.equal(fixed3.messageShapes[0].template[3], '12');

  // Another maker's message, the maker's ID itself, and three bytes off: nothing near.
  assert.equal(nearestShape(command, bytes('F0 43 10 14 12 00 00 00 18 68 F7'), { width: 3 }), null);
  assert.equal(nearestShape({ ...d50(), modelId: '77' }, bytes('F0 41 10 14 13 00 00 00 18 68 F7'), { width: 3 })?.diffs.length, 2);
  const far = d50();
  far.messageShapes = far.messageShapes.map((sh) => ({ ...sh, template: sh.template.map((t) => (t === '12' ? '22' : t === '11' ? '21' : t)) }));
  assert.equal(nearestShape({ ...far, modelId: '77' }, bytes('F0 41 10 14 12 00 00 00 18 68 F7'), { width: 3 })?.diffs.length, 2);
  const two = { ...d50(), modelId: '75', messageShapes: [{ id: 'dt1', kind: 'sysex', template: ['F0', '41', '$deviceId', '$modelId', '22', '0E', '$address', '$encodedValue', '$checksum', 'F7'], checksum: { type: 'roland-7bit', from: '$address', to: '$encodedValue' } }] };
  assert.equal(nearestShape(two, bytes('F0 41 10 74 12 0F 00 00 00 18 68 F7'), { width: 3 }), null, 'three bytes off is too far');
  assert.equal(nearestShape(two, bytes('F0 41 10 75 12 0F 00 00 00 18 68 F7'), { width: 3 })?.diffs.length, 2);
});

// A stand-in D-50: an edit buffer of bytes, RQ1 answered with a DT1, a DT1 written into the buffer.
function standIn(model, { takes = true, device = 0x10 } = {}) {
  const memory = new Map([['00 01 0A', 40]]);
  const inbound = writable(null);
  const sent = [];
  const send = (hex) => {
    sent.push(hex);
    const b = bytes(hex);
    if (b[2] !== device) return true;
    const address = hexOf(b.slice(5, 8));
    if (b[4] === 0x12 && takes) memory.set(address, b[8]);
    if (b[4] === 0x11) {
      const answer = buildMessage(model.messageShapes[0], model, { deviceId: device, address: b.slice(5, 8), data: [memory.get(address) ?? 0] });
      queueMicrotask(() => inbound.set({ hex: hexOf(answer.bytes), deviceRole: 'mainSynth' }));
    }
    return true;
  };
  return { memory, inbound, sent, send };
}
const instant = { pause: async () => {}, setTimer: (fn) => { queueMicrotask(fn); return 1; }, clearTimer: () => {} };

test('a round trip writes one value with the change message, reads it back, and puts the old one back', async () => {
  const model = {
    ...d50(),
    scopes: { patch: { kind: 'patch', label: 'Patch', base: '00 01 00', parameters: [
      { id: 'tvf-cutoff', name: 'TVF Cutoff', address: '0A', size: 1, range: { min: 0, max: 99 }, provenance: { source: 'imported', importedFrom: 'manual' } },
      { id: 'name', name: 'Name', address: '00', size: 10, encoding: { type: 'ascii' } },
    ] } },
  };
  const candidates = roundTripParameters(model);
  assert.deepEqual(candidates.map((p) => [p.paramId, p.absAddress]), [['tvf-cutoff', '00 01 0A']]);
  const synth = standIn(model);
  const result = await roundTrip(model, candidates[0], { send: synth.send, inbound: synth.inbound, accept: () => true, ...instant });
  assert.equal(result.outcome, 'written');
  assert.deepEqual([result.before, result.target, result.after, result.restored], [40, 41, 41, true]);
  assert.deepEqual([result.write, result.read, result.answer, result.deviceId], ['dt1', 'rq1', 'dt1', 0x10]);
  assert.equal(synth.memory.get('00 01 0A'), 40, 'the value is put back');
  assert.ok(synth.sent.includes('F0 41 10 14 12 00 01 0A 29 4C F7'), 'written with the D-50\'s own DT1');

  // A synth that answers and ignores the change; one that answers nothing; the top of a range.
  const deaf = standIn(model, { takes: false });
  assert.equal((await roundTrip(model, candidates[0], { send: deaf.send, inbound: deaf.inbound, ...instant })).outcome, 'unchanged');
  const silent = await roundTrip(model, candidates[0], { send: () => true, inbound: writable(null), ...instant });
  assert.equal(silent.outcome, 'no-answer');
  assert.deepEqual([otherValue(99, { min: 0, max: 99 }), otherValue(0, { min: 0, max: 1 }), otherValue(5, { min: 5, max: 5 })], [98, 1, null]);
  const waves = [{ wire: 0 }, { wire: 1 }, { wire: 4 }];
  assert.deepEqual([otherValue(1, null, waves), otherValue(4, null, waves), otherValue(0, null, [{ wire: 0 }])], [4, 1, null]);

  const kept = keepRoundTrip(model, candidates[0], ['dt1', 'rq1'], '2026-12-18');
  assert.deepEqual(kept.scopes.patch.parameters[0].provenance, { source: 'imported', importedFrom: 'manual', verifiedRoundTrip: true, verifiedOnHardware: '2026-12-18' });
  assert.equal(kept.messageShapes[0].provenance.verifiedOnHardware, true);
  assert.equal(model.scopes.patch.parameters[0].provenance.verifiedRoundTrip, undefined, 'the model passed in is left as it was');
});

test('a dump from the synth proves which way round its packing is: one order holds every value, the other does not', async () => {
  const { pack8to7 } = await import('../src/CE_Application/generated/dpd/codecs.mjs');
  const { parseDump } = await import('../src/CE_Application/generated/dpd/dumps.mjs');
  const names = ['Osc 1 Freq', 'Osc 1 Fine', 'Osc 1 Shape', 'Glide', 'Sync', 'Mix', 'Noise'];
  const model = {
    manufacturerId: '01', deviceId: '00',
    messageShapes: [],
    scopes: { program: { kind: 'patch', label: 'Program', parameters: names.map((name, k) => ({
      id: `p${k}`, name, range: k === 1 ? { min: 0, max: 255 } : { min: 0, max: 127 },
      ...(k === 1 ? { encoding: { type: 'u8' } } : {}),
    })) } },
    dumps: [{
      id: 'program', name: 'Program', kind: 'patch',
      message: { matcher: { prefix: ['F0', '01', '25', '02'], suffix: ['F7'] }, payload: { offset: 4, size: 7, pack: { type: 'packed8to7', packOrder: 'msb-low-first', groupSize: 7 } } },
      layout: names.map((_, k) => ({ param: `program.p${k}`, offset: k, size: 1 })),
      provenance: { source: 'imported', verifiedOnHardware: null },
    }],
  };
  // The synth packs top bit highest; Osc 1 Fine at 200 has its top bit set.
  const data = [24, 200, 3, 0, 1, 10, 0];
  const sent = [0xf0, 0x01, 0x25, 0x02, ...pack8to7(data, 'msb-high-first'), 0xf7];
  const [proof] = packingProof(model, sent);
  assert.equal(proof.dump, 'program');
  assert.equal(proof.current, 'msb-low-first');
  assert.equal(proof.verdict, 'proved');
  assert.equal(proof.proved, 'msb-high-first');
  const wrong = proof.orders.find((o) => o.order === 'msb-low-first');
  assert.deepEqual(wrong.outside.map((o) => [o.name, o.value]), [['Mix', 138]]);

  const kept = keepPacking(model, 'program', proof.proved, '2026-12-18');
  assert.equal(kept.dumps[0].message.payload.pack.packOrder, 'msb-high-first');
  assert.equal(kept.dumps[0].provenance.verifiedOnHardware, '2026-12-18');
  assert.deepEqual(Object.values(parseDump(kept.dumps[0], sent, kept).valuesById), data);

  // No top bit set: both orders read alike, and the card says so rather than guess.
  const plain = [0xf0, 0x01, 0x25, 0x02, ...pack8to7([24, 100, 3, 0, 1, 10, 0], 'msb-high-first'), 0xf7];
  assert.equal(packingProof(model, plain)[0].verdict, 'same');
  // Another message is none of the dump's.
  assert.deepEqual(packingProof(model, [0xf0, 0x43, 0x10, 0xf7]), []);
});
