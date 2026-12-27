// INFOrmant names what a synth sends from the device profile chosen for its input (plan step 8.2).
// Each case builds a message with the editor's own compiler, then reads it back the way INFOrmant
// receives it: one MIDI message at a time.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { createNamer, loadProfile, valueText } from '../src/Informant/profileNames.js';
import { appendBatch, filterRows } from '../src/Informant/midiDescribe.js';
import { localCompileParameter } from '../src/CE_Application/stores/deviceProfileLocalEngine.js';

const profiles = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..', 'profiles', 'test');
const load = (name) => {
  const loaded = loadProfile(readFileSync(path.join(profiles, `${name}.ceditor-device.json`), 'utf8'));
  assert.ok(loaded.ok, loaded.error);
  return loaded;
};

/** The parameter's message at that value, split as a MIDI input delivers it. */
function sent(loaded, parameterId, value) {
  const built = localCompileParameter(loaded.profile, { parameterId, value });
  assert.ok(built.ok, `${parameterId}: ${built.error}`);
  const bytes = built.hex.split(' ').map((b) => parseInt(b, 16));
  const messages = [];
  for (let i = 0; i < bytes.length;) {
    const length = bytes[i] === 0xf0 ? bytes.indexOf(0xf7, i) - i + 1 : 3;
    messages.push(bytes.slice(i, i + length));
    i += length;
  }
  return messages;
}

/** What the namer says about the last message that was not NRPN plumbing. */
function heard(namer, messages, input = '1') {
  const all = messages.map((m) => namer.name(m, input));
  return all.filter((x) => x && !x.plumbing).at(-1) ?? null;
}

test('a CC is named, and its value shown as its choice', () => {
  const loaded = load('korg-minilogue-xd');
  const namer = createNamer(loaded);
  assert.deepEqual(heard(namer, sent(loaded, 'oscillator1.octave', 42)),
    { parameterId: 'oscillator1.octave', name: 'VCO 1 OCTAVE', group: 'Oscillator 1', value: "8'" });
});

test("Korg's NRPN, with its low bits on CC 63 before the Data Entry, comes back whole", () => {
  const loaded = load('korg-minilogue-xd');
  const namer = createNamer(loaded);
  for (const value of [0, 7, 8, 117, 200]) {
    const messages = sent(loaded, 'controllers.2Range', value);
    assert.equal(messages.some((m) => m[1] === 63), true, 'the recipe sends CC 63');
    assert.equal(heard(namer, messages)?.value, String(value));
  }
});

test('a Roland DT1 is named by its address, whatever the device id', () => {
  const loaded = load('roland-gaia-sh01');
  const namer = createNamer(loaded);
  const messages = sent(loaded, 'tone3.filter.envDecayTime', 90);
  assert.equal(heard(namer, messages)?.name, 'FILTER Env Decay Time');
  assert.equal(heard(namer, messages)?.value, '90');
  const otherDevice = messages.map((m) => m.map((b, i) => (i === 2 ? 0x11 : b)));
  assert.equal(heard(createNamer(loaded), otherDevice)?.parameterId, 'tone3.filter.envDecayTime');
});

test("one NRPN number for several parameters: the value's range says which", () => {
  const loaded = load('asm-hydrasynth');
  const namer = createNamer(loaded);
  assert.equal(heard(namer, sent(loaded, 'env5.env5DelayBpmSyncOn', 3100))?.parameterId, 'env5.env5DelayBpmSyncOn');
});

test('two parameters that send the same message are both named, never one guessed', () => {
  const loaded = load('behringer-wave');
  const said = heard(createNamer(loaded), sent(loaded, 'aTuning.voice2SemiOffset', 12));
  assert.equal(said.parameterId, undefined);
  assert.match(said.name, /Voice 2 - Semi Offset \(A Tuning\) or Voice 2 - Semi Offset \(B Tuning\)/);
  assert.match(said.value, /^12: 2 parameters send the same message$/);
});

test('an NRPN the profile does not have shows its number, and the selectors are plumbing', () => {
  const namer = createNamer(load('korg-minilogue-xd'));
  assert.deepEqual(namer.name([0xb0, 99, 5], '1'), { plumbing: true });
  assert.deepEqual(namer.name([0xb0, 98, 9], '1'), { plumbing: true });
  assert.deepEqual(namer.name([0xb0, 6, 33], '1'), { name: 'NRPN 5:9', value: '33 (not in this profile)' });
});

test('each input keeps its own NRPN selection', () => {
  const loaded = load('korg-minilogue-xd');
  const namer = createNamer(loaded);
  const messages = sent(loaded, 'controllers.2Range', 100);
  for (const m of messages.slice(0, -1)) namer.name(m, 'one');
  assert.notEqual(namer.name(messages.at(-1), 'two')?.parameterId, 'controllers.2Range');
  assert.equal(namer.name(messages.at(-1), 'one')?.parameterId, 'controllers.2Range');
});

test('every NRPN and RPN parameter of every profile comes back as itself, or as one of the parameters sharing its message', () => {
  let checked = 0;
  for (const file of readdirSync(profiles).filter((f) => f.endsWith('.json'))) {
    const text = readFileSync(path.join(profiles, file), 'utf8');
    if (!/"kind": "(nrpn|rpn)"/.test(text)) continue;
    const loaded = loadProfile(text);
    assert.ok(loaded.ok, `${file}: ${loaded.error}`);
    const recipes = new Map(loaded.profile.messageRecipes.map((r) => [r.id, r]));
    for (const parameter of loaded.profile.parameters) {
      const recipe = recipes.get(parameter.messageRecipe);
      if (!['nrpn', 'rpn'].includes(recipe?.kind) || parameter.type === 'action' || parameter.access?.canWrite === false) continue;
      const value = parameter.choices?.length ? parameter.choices.at(-1).value
        : parameter.type === 'boolean' ? 1 : (parameter.range?.max ?? 127);
      const built = localCompileParameter(loaded.profile, { parameterId: parameter.id, value });
      if (!built.ok) continue;
      const said = heard(createNamer(loaded), sent(loaded, parameter.id, value));
      const where = `${file} ${parameter.id} = ${value}`;
      if (said?.parameterId) {
        assert.equal(said.parameterId, parameter.id, where);
        assert.equal(said.value, valueText(parameter, value), where);
      } else {
        assert.match(said?.value ?? '', /parameters send the same message$/, `${where}: ${JSON.stringify(said)}`);
        assert.ok(said.name.includes(parameter.name), where);
      }
      checked++;
    }
  }
  assert.ok(checked > 500, `${checked} NRPN parameters checked`);
});

test('a file that is not a device profile is refused with a reason', () => {
  assert.match(loadProfile('{').error, /JSON|Unexpected|Expected/);
  assert.match(loadProfile('[]').error, /JSON object/);
  assert.match(loadProfile('{"id":"x","parameters":[]}').error, /no parameters/);
});

test('rows carry the parameter, the search finds it, and a SysEx cut short is not named', () => {
  const loaded = load('korg-minilogue-xd');
  const namer = createNamer(loaded);
  const nameOf = (bytes, port) => namer.name(bytes, String(port));
  const cc = sent(loaded, 'oscillator1.octave', 42)[0].map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
  const { rows } = appendBatch([], {
    messages: [
      { port: 1, t: 1, hex: cc, length: 3 },
      { port: 1, t: 2, hex: 'B0 63 05', length: 3 },
      { port: 1, t: 3, hex: 'F0 42 30', length: 400 },
    ],
  }, 1, { 1: 'minilogue' }, nameOf);
  assert.equal(rows[0].parameter, "VCO 1 OCTAVE = 8'");
  assert.equal(rows[1].plumbing, true);
  assert.equal(rows[2].parameter, '');
  assert.deepEqual(filterRows(rows, 'octave').map((r) => r.number), [1]);
  assert.equal(appendBatch([], { messages: [{ port: 1, t: 1, hex: cc, length: 3 }] }, 1).rows[0].parameter, '');
});

test("a profile's own parameter on CC 100 is named, not taken for an RPN selector", () => {
  const loaded = load('behringer-pro-800');
  const said = heard(createNamer(loaded), sent(loaded, 'vca.vcaDecFine', 0));
  assert.equal(said?.parameterId, 'vca.vcaDecFine');
});

// Found by Codex's sweep of every NRPN profile (#113 review): an NRPN selection must not take
// controllers that are not its data. Each line is three bytes of decimal CC: controller and value.
const cc = (pairs) => pairs.trim().split(/\s+/).map((pair) => {
  const [controller, value] = pair.split(':').map(Number);
  return [0xb0, controller, value];
});
const said = (namer, messages) => messages.map((m) => namer.name(m, 'a')).map((r) => (r?.plumbing ? 'plumbing' : r?.parameterId ?? r?.name ?? null));

test('CC 38 after a 7-bit NRPN is a controller of its own, not the fine half', () => {
  // The Peak's recipe nrpn0101 is 7-bit, and the Peak has a parameter on CC 38.
  assert.deepEqual(said(createNamer(load('novation-peak')), cc('99:1 98:1 38:64')).at(-1), 'oscillators.oscillator2Modenv2Pitch');
  assert.deepEqual(said(createNamer(load('novation-summit')), cc('99:1 98:1 38:64')).at(-1), 'oscillators.oscillator2Modenv2Pitch');
  assert.deepEqual(said(createNamer(load('erica-lxr-02')), cc('99:1 98:1 38:64')).at(-1), 'voice1.filterFrequency');
});

test('CC 121 clears the selection and is still read as a controller', () => {
  assert.deepEqual(said(createNamer(load('erica-lxr-02')), cc('99:1 98:1 121:48')).at(-1), 'voice6.lfoFreq');
});

test("low bits held for one selection do not land on the next value after a reset", () => {
  // minilogue xd: the low bits (CC 63) sent, then Reset All Controllers, then the same NRPN with
  // only its Data Entry. 10 << 3 is 80; with the stale 7 kept it read 87.
  const namer = createNamer(load('korg-minilogue-xd'));
  const result = cc('99:0 98:20 63:7 121:0 99:0 98:20 6:10').map((m) => namer.name(m, 'a')).at(-1);
  assert.equal(result.parameterId, 'multiEngine.shapeNoise');
  assert.equal(result.value, '80');
});

test('an NRPN the profile does not have leaves its CCs to the index', () => {
  // After an unknown selection, a Data Entry is that NRPN's; any other controller is still itself.
  const namer = createNamer(load('novation-peak'));
  assert.deepEqual(said(namer, cc('99:90 98:90 6:1 38:64')).slice(2), ['NRPN 90:90', 'oscillators.oscillator2Modenv2Pitch']);
});
