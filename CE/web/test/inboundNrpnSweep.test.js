// Compare against the plain index so that a profile gaining an ordinary CC binding
// also gains coverage for that controller while an NRPN is selected.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import test from 'node:test';
import { buildInboundIndex, decodeInbound } from '../src/CE_Application/utils/inboundParameterIndex.js';
import { buildNrpnTable, createNrpnReader, decodeInboundWithNrpn } from '../src/CE_Application/utils/inboundNrpn.js';

const folder = new URL('../../profiles/test/', import.meta.url);
const load = file => JSON.parse(readFileSync(new URL(file, folder), 'utf8'));
const byte = n => n.toString(16).padStart(2, '0');

test('ordinary CC bindings survive an NRPN selection in every NRPN/RPN profile', t => {
  let profiles = 0;
  let checked = 0;
  const messages = Array.from({ length: 128 * 128 }, (_, i) => `B0 ${byte(i >> 7)} ${byte(i & 127)}`);
  for (const file of readdirSync(folder).filter(name => name.endsWith('.ceditor-device.json'))) {
    const profile = load(file);
    const nrpn = buildNrpnTable(profile);
    if (!nrpn.size) continue;
    profiles++;
    const index = buildInboundIndex(profile);
    const reader = createNrpnReader(nrpn);
    for (const hex of messages) {
      const expected = decodeInbound(index, hex);
      if (!expected) continue;
      reader.forget();
      reader.read('B0 63 01');
      reader.read('B0 62 01');
      assert.deepEqual(decodeInboundWithNrpn({ index, nrpn }, reader, hex), expected, `${file} ${hex}`);
      checked++;
    }
  }
  t.diagnostic(`${profiles} profiles, ${checked} named channel-one CC messages`);
  assert.ok(profiles > 0 && checked > 0);
});

const xd = load('korg-minilogue-xd.ceditor-device.json');
const indexed = { index: buildInboundIndex(xd), nrpn: buildNrpnTable(xd) };
function receive(...messages) {
  const reader = createNrpnReader(indexed.nrpn);
  let result;
  for (const hex of messages) result = decodeInboundWithNrpn(indexed, reader, hex);
  return result;
}

const selectNoise = ['B0 63 00', 'B0 62 14'];
const reset = 'B0 79 00';
const data = 'B0 06 0A';

test('CC 121 between selection and data cancels the selection', () => {
  assert.equal(receive(...selectNoise, reset, data), null);
});

test('minilogue XD discards held CC 63 low bits on reset before reselection', () => {
  assert.deepEqual(receive(...selectNoise, 'B0 3F 07', reset, ...selectNoise, data),
    { parameterId: 'multiEngine.shapeNoise', value: 80 });
});
