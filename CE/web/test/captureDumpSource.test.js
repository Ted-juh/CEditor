// captureDumpSource.test.js — the Designer's Capture asks the synth for the profile's own dump.
//
// A fake GAIA answers the requests its profile writes, framing each answer the way the profile says
// the real one does (header, data, Roland checksum, F7). Capture then learns a control from those
// answers, and the offset it learns has to be the offset the profile's own layout gives that
// parameter: the payload handed over is the dump's data, not the message.

import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { writable } from 'svelte/store';

import {
  SENT_BY_HAND_TIMEOUT_MS, bytesOfHex, collectDump, dumpCollector, dumpSources, dumpVariables, fromDevice, hexOf,
  messageData, tokensToBytes,
} from '../src/CE_Application/utils/captureDumpSource.js';
import { addBaseline, beginCapture, newSession, readyToCapture, recordDump, acceptHypothesis, retakeBaselines, CAPTURE_MODE } from '../src/CE_Application/utils/captureSession.js';
import { legacyToDpd } from '../src/CE_Application/generated/dpd/from-legacy-core.mjs';
import { resolveModel } from '../src/CE_Application/generated/dpd/resolve.mjs';
import { checksumOf, pack8to7 } from '../src/CE_Application/generated/dpd/codecs.mjs';

const library = JSON.parse(fs.readFileSync(new URL('../src/CE_Application/generated/dpd/dpdLibrary.json', import.meta.url)));
const modelOf = (file) => resolveModel(legacyToDpd(JSON.parse(fs.readFileSync(new URL(`../../profiles/test/${file}`, import.meta.url)))).model, library);
const gaia = modelOf('roland-gaia-sh01.ceditor-device.json');

/** Timers a test advances by hand. */
function clock() {
  let now = 0;
  const timers = new Map();
  let next = 1;
  return {
    setTimer: (fn, ms) => { const id = next++; timers.set(id, { at: now + ms, fn }); return id; },
    clearTimer: (id) => timers.delete(id),
    advance(ms) {
      now += ms;
      for (const [id, t] of [...timers]) if (t.at <= now) { timers.delete(id); t.fn(); }
    },
    get pending() { return timers.size; },
  };
}

/** A GAIA that answers a dump request with its dump, framed as the profile says. */
function fakeGaia(model, { deviceId = 0x10, ignore = 0 } = {}) {
  const inbound = writable({ ok: true, messageType: 'sysex', hex: 'F0 41 10 00 00 41 12 7F F7' });
  const dumps = model.dumps.filter((d) => d.message?.matcher && d.layout?.length);
  const state = Object.fromEntries(dumps.map((d) => [d.id, new Array(d.message.payload.size).fill(0).map((_, i) => (i * 7) % 100)]));
  const sent = [];
  let ignored = 0;
  const vars = dumpVariables(model, { deviceId });
  function frame(d) {
    const prefix = tokensToBytes(d.message.matcher.prefix, model, vars);
    const body = [...prefix, ...state[d.id]];
    const cs = d.message.checksum;
    return [...body, checksumOf(cs.type, body.slice(cs.fromOffset, cs.toOffset + 1)), 0xF7];
  }
  return {
    inbound,
    state,
    sent,
    send(hex) {
      sent.push(hex);
      if (ignored < ignore) { ignored += 1; return true; }
      const source = dumpSources(model, { variables: { deviceId } }).find((s) => s.request && hexOf(s.request) === hex);
      if (!source) return true;
      // Some chatter first: another dump, and a controller. Neither is the answer.
      inbound.set({ ok: true, messageType: 'cc', hex: 'B0 4A 40' });
      const other = dumps.find((d) => d.id !== source.id);
      if (other) inbound.set({ ok: true, messageType: 'sysex', hex: hexOf(frame(other)) });
      inbound.set({ ok: true, messageType: 'sysex', hex: hexOf(frame(dumps.find((d) => d.id === source.id))) });
      return true;
    },
  };
}

test('the profile\'s dumps, each with the request that asks for it, for the device id the role uses', () => {
  const sources = dumpSources(gaia, { variables: { deviceId: 0x11 } });
  const common = sources.find((s) => s.id === 'common');
  assert.ok(common, 'the GAIA\'s patch common dump is offered');
  assert.equal(common.askable, true);
  assert.equal(hexOf(common.request), 'F0 41 11 00 00 41 11 10 00 00 00 00 00 00 3D 33 F7');
  assert.deepEqual(common.prefix.slice(0, 3), [0xF0, 0x41, 0x11], 'the reply is matched for the same device id');
  assert.equal(common.payload.offset, 11);
  assert.equal(common.checksum, true);
  // Without a role's variables, the model's own device id.
  assert.equal(dumpSources(gaia).find((s) => s.id === 'common').request[2], 0x10);
});

test('a template byte only the engine can fill makes a dump one the synth sends by hand', () => {
  assert.equal(tokensToBytes(['F0', '$checksum', 'F7'], gaia, {}), null);
  assert.deepEqual(tokensToBytes(['F0', '$deviceId', '$part', 'F7'], gaia, { deviceId: 16 }), [0xF0, 16, 0, 0xF7]);
  assert.deepEqual(bytesOfHex('f0 41,10\n7f'), [0xF0, 0x41, 0x10, 0x7F]);
});

test('a dump asked for and answered: the data, without header, checksum or the chatter around it', async () => {
  const synth = fakeGaia(gaia);
  const source = dumpSources(gaia).find((s) => s.id === 'common');
  const t = clock();
  const payload = await collectDump(source, { send: synth.send, inbound: synth.inbound, ...t });
  assert.deepEqual(payload, synth.state.common);
  assert.equal(synth.sent.length, 1);
  assert.equal(t.pending, 0, 'no timer left behind');
});

test('Capture learns a control from those dumps, at the offset the profile\'s layout gives it', async () => {
  const synth = fakeGaia(gaia);
  const source = dumpSources(gaia).find((s) => s.id === 'common');
  const dump = gaia.dumps.find((d) => d.id === 'common');
  const entry = dump.layout.find((e) => e.offset >= 20 && !e.codec && !e.size);
  const take = () => collectDump(source, { send: synth.send, inbound: synth.inbound, ...clock() });

  let session = newSession({ mode: CAPTURE_MODE.dump, profileId: 'gaia', now: 'now', dumpId: 'common' });
  for (let i = 0; i < 3; i += 1) session = addBaseline(session, await take());
  assert.ok(readyToCapture(session));
  session = beginCapture(session);
  for (const value of [0, 64, 127]) {
    synth.state.common[entry.offset] = value;
    session = recordDump(session, await take());
  }
  assert.ok(session.hypothesis, 'a hypothesis');
  assert.deepEqual(session.hypothesis.offsets, [entry.offset], `${entry.param} is at ${entry.offset} in the common dump`);
  // The data carries no checksum, and identical baselines would let one fit by coincidence.
  assert.equal(session.checksum, false, 'none fitted');
  const kept = acceptHypothesis(session, { id: 'x', label: 'X' }).learned.at(-1);
  assert.equal(kept.dump, 'common', 'what was learned says which dump its offset is in');
});

test('a request nobody answers is sent again, then given up on with a reason', async () => {
  const lines = [];
  const synth = fakeGaia(gaia, { ignore: 1 });
  const source = dumpSources(gaia).find((s) => s.id === 'common');
  const t = clock();
  const pending = collectDump(source, { send: synth.send, inbound: synth.inbound, ...t, log: (l) => lines.push(l) });
  t.advance(source.timeoutMs);
  assert.deepEqual(await pending, synth.state.common, 'the retry was answered');
  assert.equal(synth.sent.length, 2);

  const silent = fakeGaia(gaia, { ignore: 9 });
  const t2 = clock();
  const nothing = collectDump(source, { send: silent.send, inbound: silent.inbound, ...t2, log: (l) => lines.push(l) });
  t2.advance(source.timeoutMs);
  t2.advance(source.timeoutMs);
  assert.equal(await nothing, null);
  assert.equal(silent.sent.length, 1 + source.retries);
  assert.match(lines.at(-1), /did not arrive: 0 of 1 message in 2 tries/);
});

test('no port to ask on: nothing is waited for', async () => {
  const lines = [];
  const source = dumpSources(gaia).find((s) => s.id === 'common');
  const t = clock();
  const result = await collectDump(source, { send: () => false, inbound: writable(null), ...t, log: (l) => lines.push(l) });
  assert.equal(result, null);
  assert.equal(t.pending, 0);
  assert.match(lines[0], /Could not send the request/);
});

test('a packed dump the synth sends from its own menu: waited for, unpacked, nothing sent', async () => {
  const xd = modelOf('korg-minilogue-xd.ceditor-device.json');
  const source = dumpSources(xd).find((s) => s.id === 'currentProgramDump');
  assert.equal(source.askable, false, 'its profile has no request for it');
  assert.match(source.why, /send it from the synth/);
  assert.equal(source.timeoutMs, SENT_BY_HAND_TIMEOUT_MS);

  const data = Array.from({ length: 336 }, (_, i) => (i * 37) & 0xFF);
  const wire = [...source.prefix, ...pack8to7(data, source.payload.pack.packOrder, source.payload.pack.groupSize), 0xF7];
  assert.deepEqual(messageData(source, wire).slice(0, 336), data, 'the high bits are put back');

  const inbound = writable(null);
  let sends = 0;
  const pending = collectDump(source, { send: () => { sends += 1; return true; }, inbound, ...clock() });
  inbound.set({ ok: true, messageType: 'sysex', hex: hexOf(wire) });
  assert.deepEqual((await pending).slice(0, 336), data);
  assert.equal(sends, 0);
});

test('a dump of several messages is their data end to end, and only its own messages count', () => {
  const source = { name: 'Bank', prefix: [0xF0, 0x43, 0x00], suffix: [0xF7], payload: { offset: 3, pack: null }, checksum: false, messages: 2 };
  const c = dumpCollector(source);
  assert.equal(c.take('F0 41 00 01 F7'), false, 'another maker\'s message');
  assert.equal(c.take('F0 43 00 01 02 F7'), true);
  assert.equal(c.done, false);
  assert.equal(c.take('F0 43 00 03 F7'), true);
  assert.equal(c.done, true);
  assert.equal(c.take('F0 43 00 09 F7'), false, 'nothing past the last message');
  assert.deepEqual(c.payload(), [1, 2, 3]);
});

test('a dump is taken from the profiled synth\'s device role only, not from a second synth answering too', async () => {
  // Two GAIAs on two roles answer the same request; the second's data differs at one byte.
  const ours = fakeGaia(gaia);
  const other = fakeGaia(gaia);
  other.state.common[20] = 99;
  const source = dumpSources(gaia).find((s) => s.id === 'common');
  const inbound = writable(null);
  const answer = (synth, deviceRole) => (hex) => {
    const stop = synth.inbound.subscribe((m) => { if (m?.messageType === 'sysex') inbound.set({ ...m, ...(deviceRole ? { deviceRole } : {}) }); });
    synth.send(hex);
    stop();
  };
  const send = (hex) => { answer(other, 'secondSynth')(hex); answer(ours, null)(hex); return true; };
  const t = clock();
  const payload = await collectDump(source, { send, inbound, role: 'mainSynth', ...t });
  assert.deepEqual(payload, ours.state.common, 'the role\'s own answer, an unnamed role being the default one');
  // Without a role, the first whole answer is taken, whoever sent it: the bug this guards.
  const t2 = clock();
  assert.deepEqual(await collectDump(source, { send, inbound, ...t2 }), other.state.common);
  assert.equal(fromDevice({ deviceRole: 'secondSynth' }, 'mainSynth'), false);
  assert.equal(fromDevice({}, 'mainSynth'), true);
  assert.equal(fromDevice({ deviceRole: 'secondSynth' }), true);
});

test('retaking a dump session\'s baselines keeps it from fitting a checksum its data never carries', () => {
  let session = newSession({ mode: CAPTURE_MODE.dump, profileId: 'gaia', now: 'now', dumpId: 'common' });
  session = { ...session, learned: [{ id: 'kept' }], baselines: [[1, 2, 3]], mask: [0] };
  const again = retakeBaselines(session);
  assert.equal(again.checksum, false);
  assert.deepEqual(again.baselines, []);
  assert.deepEqual(again.learned, [{ id: 'kept' }], 'what was learned stays');
  assert.equal(retakeBaselines(newSession({ mode: CAPTURE_MODE.dump, now: 'now' })).checksum, null, 'a session with no named dump may still fit one');
});
