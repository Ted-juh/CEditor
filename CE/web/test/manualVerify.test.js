// S3 of the manual importer (utils/manualVerify.js): the names read from a manual checked on the
// synth. What is held: what the synth sends while a named control moves says whether the chart was
// right, the synth wins where they differ, a name with no number gets the synth's, two controllers
// moving together or a nudge settle nothing, and only a kept verdict marks a parameter verified, in
// a model that still validates.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { candidatesToModel } from '../src/CE_Application/utils/manualImport.js';
import {
  EMPTY_LISTEN, VERDICT, awaitsHardware, controllerLabel, judge, listenTo, verifiedParameter, verifyList, verifyProgress,
} from '../src/CE_Application/utils/manualVerify.js';
import { validateProfile } from '../src/CE_Application/generated/dpd/validate.mjs';

const row = (line, name, cc, extra = {}) => ({
  key: `p1l${line}`, page: 1, line, kind: 'cc', name, group: '', cc, range: null, options: [], description: '',
  table: 'MIDI CC chart', text: name, bbox: null, notes: [], accepted: true, ...extra,
});
const model = () => candidatesToModel([
  row(1, 'Filter Cutoff', 74), row(2, 'Resonance', 71), row(3, 'Glide Time', null), row(4, 'LFO Rate', 76),
  row(5, 'Osc Wave', 9, { range: { min: 0, max: 2 }, options: [{ wire: 0, label: 'Saw' }, { wire: 1, label: 'Square' }, { wire: 2, label: 'Triangle' }] }),
], { label: 'Synth', file: 'synth.pdf' }).profile;

const hex2 = (n) => n.toString(16).padStart(2, '0');
/** A control swept end to end on channel 1, as the synth would send it. */
const sweep = (cc, from = 0, to = 127, step = 9) => {
  const out = [];
  for (let v = from; v <= to; v += step) out.push(`B0 ${hex2(cc)} ${hex2(v)}`);
  out.push(`B0 ${hex2(cc)} ${hex2(to)}`);
  return out;
};
const hear = (hexes) => hexes.reduce(listenTo, EMPTY_LISTEN).messages;

test('the parameters from a manual wait for the hardware, in the manual\'s order', () => {
  const m = model();
  assert.deepEqual(verifyList(m).map((e) => [e.name, e.wire && controllerLabel(e.wire)]),
    [['Filter Cutoff', 'CC 74'], ['Resonance', 'CC 71'], ['Glide Time', null], ['LFO Rate', 'CC 76'], ['Osc Wave', 'CC 9']]);
  assert.deepEqual(verifyProgress(m), { done: 0, of: 5 });
});

test('the synth agrees, disagrees, or says what the chart did not', () => {
  const [cutoff, resonance, glide] = verifyList(model());
  const agrees = judge(cutoff, hear(sweep(74)));
  assert.equal(agrees.verdict, VERDICT.agrees);
  assert.deepEqual(agrees.heard, { kind: 'cc', number: 74, channel: 1 });
  assert.deepEqual(agrees.range, { min: 0, max: 127 });
  assert.match(agrees.why, /CC 74, from 0 to 127, as the manual says/);

  const differs = judge(resonance, hear(sweep(72)));
  assert.equal(differs.verdict, VERDICT.differs);
  assert.match(differs.why, /sent CC 72.*the manual says CC 71/);

  const found = judge(glide, hear(sweep(5)));
  assert.equal(found.verdict, VERDICT.found);
  assert.deepEqual(found.heard, { kind: 'cc', number: 5, channel: 1 });
});

test('idle chatter beside a sweep does not take it; two controls ganged or a nudge settle nothing', () => {
  const [cutoff] = verifyList(model());
  // A mod wheel resting with a little jitter while the cutoff sweeps.
  const chatter = sweep(74).flatMap((h, i) => [h, `B0 01 ${hex2(40 + (i % 3))}`]);
  assert.equal(judge(cutoff, hear(chatter)).verdict, VERDICT.agrees);

  const ganged = sweep(74).flatMap((h, i) => [h, `B0 4B ${hex2(Math.min(127, i * 9))}`]);
  const unclear = judge(cutoff, hear(ganged));
  assert.equal(unclear.verdict, VERDICT.unclear);
  assert.match(unclear.why, /two controllers moved together/);

  assert.equal(judge(cutoff, hear(['B0 4A 40', 'B0 4A 42'])).verdict, VERDICT.unclear);
  assert.equal(judge(cutoff, []).verdict, VERDICT.nothing);
});

test('a switch travels only as far as its positions', () => {
  const wave = verifyList(model())[4];
  assert.equal(wave.span, 2);
  const clicked = judge(wave, hear(['B0 09 00', 'B0 09 01', 'B0 09 02']));
  assert.equal(clicked.verdict, VERDICT.agrees);
  assert.deepEqual(clicked.range, { min: 0, max: 2 });
  assert.equal(judge(wave, hear(['B0 09 01'])).verdict, VERDICT.unclear, 'one position is not a reading');
});

test('NRPNs are read as the parameter that moved, and SysEx and notes are passed over', () => {
  const [, , glide] = verifyList(model());
  const nrpn = [];
  for (let v = 0; v <= 127; v += 16) nrpn.push('B0 63 01', 'B0 62 20', `B0 06 ${hex2(v)}`);
  nrpn.push('B0 63 01', 'B0 62 20', 'B0 06 7F');
  const heard = judge(glide, hear(['F0 41 10 F7', '90 3C 64', ...nrpn]));
  assert.equal(heard.verdict, VERDICT.found);
  assert.equal(controllerLabel(heard.heard), 'NRPN 01 20');
  assert.equal(listenTo(EMPTY_LISTEN, 'F0 7E 7F 06 01 F7'), EMPTY_LISTEN);
});

test('a kept verdict marks the parameter verified with the synth\'s controller, and the model validates', () => {
  const m = model();
  const list = verifyList(m);
  const keep = (entry, hexes) => {
    const params = m.scopes[entry.scope].parameters;
    params[entry.index] = verifiedParameter(params[entry.index], judge(entry, hear(hexes)), { today: '2026-12-17' });
    return params[entry.index];
  };
  const resonance = keep(list[1], sweep(72));
  assert.deepEqual(resonance.wires, [{ dir: 'write', msg: 'cc', cc: 72 }, { dir: 'rxLive', msg: 'cc', cc: 72 }]);
  assert.equal(resonance.provenance.verifiedOnHardware, '2026-12-17');
  assert.equal(resonance.provenance.confirmations, 1);
  assert.equal(resonance.provenance.source, 'imported', 'the name still came from the manual');
  assert.equal(awaitsHardware(resonance), false);

  const glide = keep(list[2], sweep(5));
  assert.equal(glide.access.write, true);
  assert.deepEqual(glide.encoding, { type: 'u7' });
  assert.deepEqual(glide.range, { min: 0, max: 127 });

  // Moved on channel 3 of a synth set to channel 1: the wire says channel 3, as it was heard.
  const onThree = sweep(72).map((hex) => `B2${hex.slice(2)}`);
  const part = verifiedParameter(m.scopes[list[1].scope].parameters[list[1].index], judge(list[1], hear(onThree)), { today: '2026-12-17' });
  assert.deepEqual(part.wires[0], { dir: 'write', msg: 'cc', cc: 72, channel: 3 });
  const own = verifiedParameter(m.scopes[list[1].scope].parameters[list[1].index], judge(list[1], hear(onThree)), { today: '2026-12-17', deviceChannel: 3 });
  assert.deepEqual(own.wires[0], { dir: 'write', msg: 'cc', cc: 72 });

  // Nothing kept from a verdict that settled nothing.
  const lfo = m.scopes[list[3].scope].parameters[list[3].index];
  assert.equal(verifiedParameter(lfo, judge(list[3], hear(['B0 4C 40']))), lfo);

  assert.deepEqual(verifyProgress(m), { done: 2, of: 5 });
  assert.deepEqual(verifyList(m).map((e) => e.name), ['Filter Cutoff', 'LFO Rate', 'Osc Wave']);
  const { ok, errors } = validateProfile(m);
  assert.ok(ok, errors?.join('; '));
});
