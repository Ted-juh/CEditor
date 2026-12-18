// captureHarvest.test.js — what a Capture session learned, written into the profile.
//
// Two profiles: a new one (Generic MIDI CC's ten controllers) for what is learned live, and the GAIA
// for what is learned from a dump, with one of its layout entries taken out so there is something
// to find. Each written profile still validates, still emits for the engine, and its dump still
// reads back what it writes.

import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';

import {
  ADDRESS, OUTCOME, addressOffset, dumpStart, harvestIntoModel, harvestSummary, learnedCodec, learnedWire, manualAtOffset, markWritten, offsetAddress,
  stillWritten, wireChannel,
} from '../src/CE_Application/utils/captureHarvest.js';
import { candidatesToModel } from '../src/CE_Application/utils/manualImport.js';
import { verifyList } from '../src/CE_Application/utils/manualVerify.js';
import { CONFIDENCE } from '../src/CE_Application/utils/captureInference.js';
import { newProfileModel } from '../src/CE_Application/editor/dpd/dpdNewProfile.js';
import { legacyToDpd } from '../src/CE_Application/generated/dpd/from-legacy-core.mjs';
import { resolveModel } from '../src/CE_Application/generated/dpd/resolve.mjs';
import { validateProfile } from '../src/CE_Application/generated/dpd/validate.mjs';
import { buildLegacyProfile } from '../src/CE_Application/generated/dpd/emit-legacy-core.mjs';
import { assembleDump, dumpRoundTrip, parseDump } from '../src/CE_Application/generated/dpd/dumps.mjs';

const library = JSON.parse(fs.readFileSync(new URL('../src/CE_Application/generated/dpd/dpdLibrary.json', import.meta.url)));
const TODAY = '2026-12-17';
const fresh = () => newProfileModel(library, { id: 'test.synth', name: 'Test Synth' });
const gaiaModel = () => legacyToDpd(JSON.parse(fs.readFileSync(new URL('../../profiles/test/roland-gaia-sh01.ceditor-device.json', import.meta.url)))).model;

const live = (label, controller, extra = {}) => ({
  id: label, label, group: '', kind: 'cc', controller, offsets: [], range: { min: 0, max: 127 },
  valueType: 'continuous', confidence: CONFIDENCE.probable, ...extra,
});
const fromDump = (label, dump, offsets, kind = 'u7', extra = {}) => ({
  id: label, label, group: '', kind, dump, offsets, encoding: { type: kind }, confidence: CONFIDENCE.probable, ...extra,
});
const session = (...learned) => ({ learned });
const all = (model) => Object.values(model.scopes).flatMap((s) => s.parameters);
const errorsOf = (model) => validateProfile(model).errors;
// The parameter a GAIA layout entry names: its id is the whole reference in the global scope
// ("common.monoSwitch"), and the end of it in a repeated one ("tone1.osc.wave").
const scopeOf = (model, p) => Object.keys(model.scopes).find((k) => model.scopes[k].parameters.includes(p));
const holderOf = (model, ref) => all(model).find((p) => p.id === ref) ?? all(model).find((p) => ref.endsWith(`.${p.id}`));

test('a controller learned live becomes a parameter with its write and rxLive wires', () => {
  const before = fresh();
  const { model, results } = harvestIntoModel(before, session(
    live('Grit', 80, { group: 'Drive', confidence: CONFIDENCE.confirmed }),
    live('Fine Tune', 300, { kind: 'nrpn', range: { min: 0, max: 100 } }),
  ), { today: TODAY });
  assert.deepEqual(results.map((r) => r.outcome), [OUTCOME.added, OUTCOME.added]);
  const grit = all(model).find((p) => p.name === 'Grit');
  assert.equal(grit.id, 'drive.grit');
  assert.equal(grit.group, 'Drive');
  assert.deepEqual(grit.wires, [{ dir: 'write', msg: 'cc', cc: 80 }, { dir: 'rxLive', msg: 'cc', cc: 80 }]);
  assert.equal(grit.provenance.source, 'learn');
  assert.equal(grit.provenance.verifiedOnHardware, TODAY, 'a confirmed entry is confirmed on the hardware');
  const fine = all(model).find((p) => p.name === 'Fine Tune');
  assert.deepEqual(fine.wires[0], { dir: 'write', msg: 'nrpn', nrpn: '02 2C' });
  assert.deepEqual(fine.range, { min: 0, max: 100 }, 'the sweep\'s range');
  assert.equal(fine.provenance.verifiedOnHardware, null, 'probable is not confirmed');
  assert.deepEqual(errorsOf(model), errorsOf(before), 'nothing the validator did not already say');
  assert.equal(all(before).some((p) => p.name === 'Grit'), false, 'the model handed in is untouched');

  const legacy = buildLegacyProfile(resolveModel(model, library), { legacyId: 'test-synth' });
  assert.ok(legacy.parameters.some((p) => p.id === 'drive.grit'), 'the engine gets it');
  assert.ok(legacy.messageRecipes.some((r) => r.kind === 'cc' && r.controller === 80));
});

test('a controller the profile already has: the same name confirms it, another name is not written', () => {
  const before = fresh();
  const holder = all(before).find((p) => p.wires?.some((w) => w.msg === 'cc' && w.cc === 7));
  const { model, results } = harvestIntoModel(before, session(
    live(holder.name.toUpperCase(), 7, { confidence: CONFIDENCE.confirmed }),
    live('Drive', 7),
  ), { today: TODAY });
  assert.equal(results[0].outcome, OUTCOME.confirmed);
  assert.equal(all(model).find((p) => p.id === holder.id).provenance.verifiedOnHardware, TODAY);
  assert.equal(results[1].outcome, OUTCOME.skipped);
  assert.match(results[1].why, new RegExp(`CC 7 is already ${holder.name} in the profile`));
  assert.equal(all(model).length, all(before).length);
});

test('a name the profile has with no controller gets the one the synth sent', () => {
  const before = fresh();
  before.scopes.global.parameters.push({ id: 'cutoff', name: 'Cutoff', valueType: 'continuous', range: { min: 0, max: 127 } });
  const { model, results } = harvestIntoModel(before, session(live('cutoff', 75)), { today: TODAY });
  assert.equal(results[0].outcome, OUTCOME.extended);
  const cutoff = all(model).find((p) => p.id === 'cutoff');
  assert.deepEqual(cutoff.wires.map((w) => w.dir), ['write', 'rxLive']);
  assert.equal(cutoff.access.write, true);
});

test('guesses, conflicts and shapes with no codec are not written, and say why', () => {
  const { model, results } = harvestIntoModel(fresh(), session(
    live('Maybe', 81, { confidence: CONFIDENCE.candidate }),
    live('Fight', 82, { confidence: CONFIDENCE.conflict }),
    fromDump('Wide', 'whatever', [3, 4, 5], 'multi'),
  ));
  assert.ok(results.every((r) => r.outcome === OUTCOME.skipped));
  assert.match(results[0].why, /still a guess/);
  assert.match(results[1].why, /conflict/);
  assert.match(results[2].why, /no dump "whatever"/);
  assert.equal(all(model).length, all(fresh()).length);
  assert.equal(harvestSummary(results), '3 not added');
});

test('nothing is written twice', () => {
  const s = session(live('Grit', 80), live('Maybe', 81, { confidence: CONFIDENCE.candidate }));
  const first = harvestIntoModel(fresh(), s, { today: TODAY });
  const marked = markWritten(s, first.results, { now: 'then' });
  assert.deepEqual(marked.learned[0].written, { scope: 'global', id: 'grit', outcome: OUTCOME.added, at: 'then' });
  assert.equal(marked.learned[1].written, undefined);
  const again = harvestIntoModel(first.model, marked);
  assert.equal(again.results[0].outcome, OUTCOME.written);
  assert.equal(all(again.model).filter((p) => p.name === 'Grit').length, 1);
  assert.equal(markWritten(marked, again.results), marked, 'nothing new to mark');
  // Undone in the Designer: the parameter is gone from the model, and the entry can go in again.
  const undone = harvestIntoModel(fresh(), marked);
  assert.equal(undone.results[0].outcome, OUTCOME.added);
});

test('bytes learned from a dump become a parameter and its place in that dump\'s layout', () => {
  const before = gaiaModel();
  const common = before.dumps.find((d) => d.id === 'common');
  // Take one plain byte out of the layout: the profile no longer knows what lives there.
  const gone = common.layout.findIndex((e) => e.offset >= 20 && !e.codec && !e.size);
  const offset = common.layout[gone].offset;
  common.layout.splice(gone, 1);
  const errorsBefore = errorsOf(before);

  const { model, results } = harvestIntoModel(before, session(fromDump('Mystery Level', 'common', [offset])), { today: TODAY });
  assert.equal(results[0].outcome, OUTCOME.added, results[0].why);
  const entry = model.dumps.find((d) => d.id === 'common').layout.find((e) => e.offset === offset);
  assert.ok(entry, 'a layout entry at the offset Capture found');
  const { scope, id } = results[0];
  const neighbour = common.layout.find((e) => e.offset === offset - 1) ?? common.layout[0];
  assert.equal(scope, scopeOf(before, holderOf(before, neighbour.param)), 'where the common dump\'s other fields are');
  assert.equal(entry.param, `${scope}.${id}`, 'named by its resolved id');
  const p = model.scopes[scope].parameters.find((x) => x.id === id);
  assert.equal(p.name, 'Mystery Level');
  assert.deepEqual(p.access, { read: true, write: false, source: 'bulkDump' });
  assert.deepEqual(p.range, { min: 0, max: 127 });
  assert.deepEqual(errorsOf(model), errorsBefore);

  // It reads back out of a dump, and the dump still round-trips with it in.
  const resolved = resolveModel(model, library);
  const dump = resolved.dumps.find((d) => d.id === 'common');
  assert.equal(dumpRoundTrip(dump, resolved).ok, true);
  const bytes = assembleDump(dump, { [entry.param]: 99 }, resolved);
  assert.equal(bytes[dump.message.payload.offset + offset], 99, 'written at its offset');
  assert.equal(parseDump(dump, bytes, resolved).valuesById[entry.param], 99, 'and read back from there');
  assert.ok(buildLegacyProfile(resolved, { legacyId: 'gaia-test' }).dumpDefinitions.find((d) => d.id === 'common').mappings.some((m) => m.offset === offset));
});

test('an offset the dump already maps: the same name confirms it, another is not written', () => {
  const before = gaiaModel();
  const common = before.dumps.find((d) => d.id === 'common');
  const mapped = common.layout.find((e) => e.offset >= 20 && !e.codec && !e.size);
  const holder = holderOf(before, mapped.param);
  const { model, results } = harvestIntoModel(before, session(
    fromDump(holder.name, 'common', [mapped.offset], 'u7', { confidence: CONFIDENCE.confirmed }),
    fromDump('Something Else', 'common', [mapped.offset]),
  ), { today: TODAY });
  assert.equal(results[0].outcome, OUTCOME.confirmed, results[0].why);
  assert.equal(all(model).find((p) => p.id === holder.id && p.name === holder.name).provenance.verifiedOnHardware, TODAY);
  assert.equal(results[1].outcome, OUTCOME.skipped);
  assert.match(results[1].why, new RegExp(`offset ${mapped.offset} of .* is already ${holder.name} in the profile`));
});

test('a byte inside a wider field is that field\'s: the patch name\'s twelve bytes', () => {
  const before = gaiaModel();
  const name = before.dumps.find((d) => d.id === 'common').layout.find((e) => e.offset === 0);
  const { results } = harvestIntoModel(before, session(fromDump('Something', 'common', [5])));
  assert.equal(results[0].outcome, OUTCOME.skipped);
  assert.match(results[0].why, new RegExp(`offset 5 of .* is already ${holderOf(before, name.param).name}`));
});

test('a name the profile has, missing from the dump, gets its place there', () => {
  const before = gaiaModel();
  const common = before.dumps.find((d) => d.id === 'common');
  const gone = common.layout.findIndex((e) => e.offset >= 20 && !e.codec && !e.size);
  const [removed] = common.layout.splice(gone, 1);
  const holder = holderOf(before, removed.param);
  const { model, results } = harvestIntoModel(before, session(fromDump(holder.name, 'common', [removed.offset])));
  assert.equal(results[0].outcome, OUTCOME.extended, results[0].why);
  const entry = model.dumps.find((d) => d.id === 'common').layout.find((e) => e.offset === removed.offset);
  assert.equal(entry.param, `${scopeOf(before, holder)}.${holder.id}`);
  // Undone, the parameter is still there and its place in the dump is not: it can be added again.
  const s1 = markWritten(session(fromDump(holder.name, 'common', [removed.offset])), results);
  assert.equal(harvestIntoModel(model, s1).results[0].outcome, OUTCOME.written);
  assert.equal(harvestIntoModel(before, s1).results[0].outcome, OUTCOME.extended);
});

test('codecs: one byte, two, nibbles, and bits; nothing for a shape Capture could not read', () => {
  assert.deepEqual(learnedCodec(fromDump('a', 'd', [4])), { encoding: { type: 'u7' }, size: 1, range: { min: 0, max: 127 } });
  assert.deepEqual(learnedCodec(fromDump('a', 'd', [4, 5], 'u14')).range, { min: 0, max: 16383 });
  assert.deepEqual(learnedCodec({ kind: 'nibbles', offsets: [4, 5], encoding: { type: 'nibbles', bytes: 2 } }).encoding, { type: 'nibbles', bytes: 2 });
  const bits = learnedCodec({ kind: 'bitslice', offsets: [9], encoding: { type: 'bitslice', slices: [{ byte: 0, mask: 0b01100, shift: 2 }] } });
  assert.deepEqual(bits.codec, { type: 'bitslice', slices: [{ byte: 0, fromBit: 2, toBit: 3, valueShift: 0 }] });
  assert.deepEqual(bits.range, { min: 0, max: 3 });
  assert.equal(learnedCodec({ kind: 'scattered', offsets: [1, 9] }), null);
  assert.equal(learnedWire({ kind: 'cc', controller: 128 }), null);
  assert.deepEqual(learnedWire({ kind: 'nrpn', controller: 129 }), { msg: 'nrpn', nrpn: '01 01' });
});

// --- A manual's addresses, checked against a dump ----------------------------------------------------

/** What the importer makes of an address map with two blocks, and a dump of the first block. */
function manualWithDump(shift = 0) {
  const row = (group, name, bytes, line) => ({ accepted: true, name, group, address: { bytes }, page: 4, line });
  const at = (n) => [Math.floor((n + shift) / 128), (n + shift) % 128];
  const { profile } = candidatesToModel([
    row('Patch Common', 'Level', at(0x0B), 1),
    row('Patch Common', 'Pan', at(0x0C), 2),
    row('Patch Common', 'Arp Grid', at(0x85), 3),
    row('Tone', 'Level', [0x00, 0x10], 4),
  ], { label: 'Address Synth' });
  profile.dumps = [{
    id: 'common', name: 'Patch Common',
    message: { matcher: { prefix: ['F0', '41', '10', '12'], suffix: ['F7'] }, payload: { offset: 4, size: 140 } },
    layout: [],
  }];
  return profile;
}

test('an address is the offset of its byte in its block\'s dump, seven bits a byte', () => {
  assert.equal(addressOffset('00 0B'), 11);
  assert.equal(addressOffset('01 05'), 133);
  assert.equal(addressOffset('00 80'), null, 'not a 7-bit address');
  assert.equal(offsetAddress(133, 2), '01 05');
  assert.equal(offsetAddress(11, 4), '00 00 00 0B');
});

test('what the manual puts at the byte that moved: one name per block that has that address', () => {
  const model = manualWithDump();
  assert.deepEqual(manualAtOffset(model, 11).map((m) => `${m.group} · ${m.name}`), ['Patch Common · Level']);
  assert.deepEqual(manualAtOffset(model, 133).map((m) => m.name), ['Arp Grid']);
  assert.deepEqual(manualAtOffset(model, 50), []);
  // The verify card knows a parameter with no controller has an address to learn from a dump.
  assert.equal(verifyList(model).find((e) => e.name === 'Pan').address, '00 0C');
});

test('the dump agrees with the manual\'s address: the parameter gets its place, and is confirmed', () => {
  const before = manualWithDump();
  const { model, results } = harvestIntoModel(before, session(
    fromDump('Level', 'common', [11], 'u7', { group: 'Patch Common', confidence: CONFIDENCE.confirmed }),
  ), { today: TODAY });
  assert.equal(results[0].outcome, OUTCOME.extended, results[0].why);
  assert.equal(results[0].address, ADDRESS.agrees);
  assert.match(results[0].why, /where the manual's address 00 0B puts it/);
  const level = all(model).find((p) => p.group === 'Patch Common' && p.name === 'Level');
  assert.equal(level.provenance.verifiedOnHardware, TODAY);
  assert.equal(level.address, '00 0B');
  assert.deepEqual(model.dumps[0].layout, [{ param: `global.${level.id}`, offset: 11 }]);
  const tone = all(model).find((p) => p.group === 'Tone');
  assert.equal(tone.provenance.verifiedOnHardware, null, 'the other block\'s Level is not this one');
  assert.deepEqual(errorsOf(model), errorsOf(before));
  assert.ok(buildLegacyProfile(resolveModel(model, library), { legacyId: 'address-synth' }).dumpDefinitions[0].mappings.length === 1);
});

test('the dump disagrees: the synth is believed, the address rewritten, and both are said', () => {
  const { model, results } = harvestIntoModel(manualWithDump(), session(fromDump('Pan', 'common', [13])), { today: TODAY });
  assert.equal(results[0].address, ADDRESS.differs);
  assert.match(results[0].why, /the manual printed 00 0C, the synth puts it at 00 0D, and the synth is believed/);
  const pan = all(model).find((p) => p.name === 'Pan');
  assert.equal(pan.address, '00 0D');
  assert.equal(pan.provenance.verifiedOnHardware, null, 'probable, so not confirmed on the hardware');
});

test('a name the manual repeats is told apart by the offset when no group was given', () => {
  const { model, results } = harvestIntoModel(manualWithDump(), session(fromDump('level', 'common', [16])));
  assert.equal(results[0].address, ADDRESS.agrees, results[0].why);
  const tone = all(model).find((p) => p.group === 'Tone');
  assert.equal(model.dumps[0].layout[0].param, `global.${tone.id}`);
});

// --- A dump that does not start at its block's first address -----------------------------------------

test('a dump that starts further in: two bytes off by the same amount say where, and agree', () => {
  // The block's name (sixteen bytes) is not in this dump, so its offset 0 is address 00 10.
  const before = manualWithDump(16);
  const s = session(fromDump('Level', 'common', [11], 'u7', { group: 'Patch Common' }), fromDump('Pan', 'common', [12]));
  assert.deepEqual(dumpStart(before, 'common', s.learned), { start: 16, from: 'session' });
  const { model, results } = harvestIntoModel(before, s, { today: TODAY });
  assert.deepEqual(results.map((r) => r.address), [ADDRESS.agrees, ADDRESS.agrees], results.map((r) => r.why).join(' / '));
  assert.match(results[0].why, /where the manual's address 00 1B puts it, the dump starting at address 00 10/);
  assert.equal(all(model).find((p) => p.name === 'Pan').address, '00 1C', 'the manual kept');
  // Once placed, the dump's own fields say where it starts, and the manual is offered at the right byte.
  assert.deepEqual(dumpStart(model, 'common'), { start: 16, from: 'profile' });
  assert.deepEqual(manualAtOffset(model, 133, { dumpId: 'common' }).map((m) => m.name), ['Arp Grid']);
  assert.deepEqual(manualAtOffset(model, 133 + 16, { dumpId: 'common' }), [], 'not where it would be from the block\'s start');
});

test('one byte off on its own is a misprint as likely as a dump starting elsewhere: the synth is believed', () => {
  const before = manualWithDump(16);
  const s = session(fromDump('Pan', 'common', [12]));
  assert.deepEqual(dumpStart(before, 'common', s.learned), { start: 0, from: null });
  const { model, results } = harvestIntoModel(before, s, { today: TODAY });
  assert.equal(results[0].address, ADDRESS.differs);
  assert.equal(all(model).find((p) => p.name === 'Pan').address, '00 0C');
  // A dump the profile already places at its block's start keeps a lone disagreement a misprint too.
  const placed = manualWithDump();
  const level = all(placed).find((p) => p.group === 'Patch Common' && p.name === 'Level');
  placed.dumps[0].layout.push({ param: `global.${level.id}`, offset: 11 });
  assert.deepEqual(dumpStart(placed, 'common', session(fromDump('Pan', 'common', [20]), fromDump('Arp Grid', 'common', [141])).learned), { start: 0, from: 'profile' });
});

test('whole addresses and a manual\'s within-block ones are counted apart', () => {
  const model = gaiaModel();
  // The GAIA's own parameters carry whole addresses: its common dump is the block at 10 00 00 00.
  assert.deepEqual(dumpStart(model, 'common', [], 4), { start: addressOffset('10 00 00 00'), from: 'profile' });
  assert.deepEqual(dumpStart(model, 'common', [], 2), { start: 0, from: null });
});

test('a controller heard on a channel other than the device\'s keeps that channel in its wires', () => {
  const before = fresh();
  const { model, results } = harvestIntoModel(before, session(
    live('Part Level', 85, { channel: 5 }),
    live('Grit', 80, { channel: 1 }),
  ), { today: TODAY });
  assert.deepEqual(results.map((r) => r.outcome), [OUTCOME.added, OUTCOME.added]);
  const level = all(model).find((p) => p.name === 'Part Level');
  assert.deepEqual(level.wires, [{ dir: 'write', msg: 'cc', cc: 85, channel: 5 }, { dir: 'rxLive', msg: 'cc', cc: 85, channel: 5 }]);
  const grit = all(model).find((p) => p.name === 'Grit');
  assert.deepEqual(grit.wires[0], { dir: 'write', msg: 'cc', cc: 80 }, 'the device\'s own channel is left to the role');
  assert.deepEqual(errorsOf(model), errorsOf(before));
  const legacy = buildLegacyProfile(resolveModel(model, library), { legacyId: 'test-synth' });
  assert.ok(legacy.parameters.some((p) => p.id === level.id), 'the engine gets it');

  // A synth set to channel 5: CC 85 there is its own, and CC 80 on 1 is not.
  const onFive = harvestIntoModel(fresh(), session(live('Part Level', 85, { channel: 5 }), live('Grit', 80, { channel: 1 })), { today: TODAY, deviceChannel: 5 }).model;
  assert.deepEqual(all(onFive).find((p) => p.name === 'Part Level').wires[0], { dir: 'write', msg: 'cc', cc: 85 });
  assert.deepEqual(all(onFive).find((p) => p.name === 'Grit').wires[0], { dir: 'write', msg: 'cc', cc: 80, channel: 1 });

  // Written is written on its own channel: the same CC on another channel is a different control.
  const entry = { ...live('Part Level', 85, { channel: 5 }), written: { scope: scopeOf(model, level), id: level.id } };
  assert.equal(stillWritten(entry, model), true);
  assert.equal(stillWritten({ ...entry, channel: 6 }, model), false);
  assert.equal(wireChannel(null), null);
  assert.equal(wireChannel(17), null);
  assert.deepEqual(learnedWire({ kind: 'nrpn', controller: 129, channel: 3 }), { msg: 'nrpn', nrpn: '01 01', channel: 3 });
});
