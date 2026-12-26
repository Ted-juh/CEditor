// editorInboundNrpn.test.js — the editor's panel following an NRPN knob turned on the synth.
//
// Beside editorInboundFollow.test.js, through the same real stores. An NRPN arrives as several CCs,
// one at a time, and utils/inboundNrpn.js holds what was selected until the value comes.

import test from 'node:test';
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';
import { get } from 'svelte/store';

import { followInboundMessage } from '../src/CE_Application/stores/deviceProfileSession.js';
import { deviceRoleMappings, deviceRuntimeState, profileSources } from '../src/CE_Application/stores/deviceProfileStores.js';
import { clearInboundIndexCache } from '../src/CE_Application/stores/inboundIndexCache.js';
import { readText } from './support/readText.mjs';

// One parameter on a declared CC, as in editorInboundFollow.test.js.
const PROFILE = {
  schemaVersion: 1,
  id: 'test-follow-nrpn',
  identity: { manufacturerId: ['41'] },
  messageRecipes: [{ id: 'cutoffCc', kind: 'cc', channel: '$channel', controller: 102, value: '$encodedValue' }],
  parameters: [{
    id: 'tone1.filter.cutoff', name: 'FILTER Cutoff', type: 'integer', range: { min: 0, max: 127 },
    encoding: { type: 'u7' }, messageRecipe: 'cutoffCc', inbound: [{ kind: 'cc', controller: 102 }],
  }],
};

function setUp() {
  clearInboundIndexCache();
  deviceRuntimeState.set({});
  deviceRoleMappings.set({ primary: { role: 'primary', profileId: PROFILE.id } });
  profileSources.set({ [PROFILE.id]: { profileId: PROFILE.id, source: JSON.stringify(PROFILE) } });
}

const valueFor = (role, parameterId) => get(deviceRuntimeState)?.[role]?.[parameterId];

// An NRPN is several CCs, and a MIDI input delivers them one at a time, which the index (one message,
// one parameter) could not read: an NRPN knob turned on the synth moved nothing on the panel. With
// every NRPN profile in the library, that was 65 instruments. utils/inboundNrpn.js remembers the
// selection per role until the value arrives.
test("an NRPN, sent as the synth sends it, one CC at a time, moves its parameter", async () => {
  const { localCompileParameter } = await import('../src/CE_Application/stores/deviceProfileLocalEngine.js');
  const cases = [
    ['asm-hydrasynth', 'osc.allOscCent', 64],          // 14-bit, CC 6 and 38
    ['korg-minilogue-xd', 'controllers.2Range', 100],  // Korg's low bits on CC 63 first
    ['oberheim-ob-6', 'sequencer.recOnOff', 1],         // on 127:127, MIDI's "nothing selected"
  ];
  for (const [file, parameterId, value] of cases) {
    const source = readText(fileURLToPath(new URL(`../../profiles/test/${file}.ceditor-device.json`, import.meta.url)));
    const profile = JSON.parse(source);
    clearInboundIndexCache();
    deviceRuntimeState.set({});
    deviceRoleMappings.set({ primary: { role: 'primary', profileId: profile.id } });
    profileSources.set({ [profile.id]: { profileId: profile.id, source } });
    const hex = localCompileParameter(profile, { parameterId, value }).hex;
    for (const message of hex.match(/(?:[0-9A-F]{2} ?){3}/g)) followInboundMessage({ deviceRole: 'primary', hex: message.trim() });
    assert.equal(valueFor('primary', parameterId), value, `${file} ${parameterId}`);
    assert.equal(Object.keys(get(deviceRuntimeState).primary ?? {}).length, 1, `${file}: only that parameter moved`);
  }
});

test('the selector CCs of an NRPN move nothing on their own', () => {
  setUp();
  followInboundMessage({ deviceRole: 'primary', hex: 'B0 63 00' });
  followInboundMessage({ deviceRole: 'primary', hex: 'B0 62 05' });
  assert.deepEqual(get(deviceRuntimeState), {});
});

test('a remapped role forgets the NRPN selected before', async () => {
  const { localCompileParameter } = await import('../src/CE_Application/stores/deviceProfileLocalEngine.js');
  // The selection came from the old input; the new one's Data Entry is not for it.
  const source = readText(fileURLToPath(new URL('../../profiles/test/asm-hydrasynth.ceditor-device.json', import.meta.url)));
  const profile = JSON.parse(source);
  clearInboundIndexCache();
  deviceRuntimeState.set({});
  deviceRoleMappings.set({ primary: { role: 'primary', profileId: profile.id, midiInput: { id: 'a' } } });
  profileSources.set({ [profile.id]: { profileId: profile.id, source } });
  // osc.allOscCent's NRPN, selected on input a; its value then arrives on input b.
  const [select99, select98, coarse, fine] = localCompileParameter(profile, { parameterId: 'osc.allOscCent', value: 64 })
    .hex.match(/(?:[0-9A-F]{2} ?){3}/g).map((m) => m.trim());
  followInboundMessage({ deviceRole: 'primary', hex: select99 });
  followInboundMessage({ deviceRole: 'primary', hex: select98 });
  deviceRoleMappings.set({ primary: { role: 'primary', profileId: profile.id, midiInput: { id: 'b' } } });
  followInboundMessage({ deviceRole: 'primary', hex: coarse });
  followInboundMessage({ deviceRole: 'primary', hex: fine });
  assert.deepEqual(get(deviceRuntimeState).primary ?? {}, {});

  // The same mapping again, as the store hands it out after another role changed: the selection
  // made before it is kept.
  followInboundMessage({ deviceRole: 'primary', hex: select99 });
  followInboundMessage({ deviceRole: 'primary', hex: select98 });
  deviceRoleMappings.set({ primary: { role: 'primary', profileId: profile.id, midiInput: { id: 'b' } }, other: { role: 'other' } });
  followInboundMessage({ deviceRole: 'primary', hex: coarse });
  followInboundMessage({ deviceRole: 'primary', hex: fine });
  assert.equal(get(deviceRuntimeState).primary?.['osc.allOscCent'], 64);
});
