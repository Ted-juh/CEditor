import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { buildInboundIndex, decodeInbound, matchInbound } from '../src/CE_Application/utils/inboundParameterIndex.js';
import { createParameterCompiler } from '../src/CE_Application/stores/deviceProfileLocalEngine.js';

const root = new URL('../../profiles/test/', import.meta.url);
const read = file => JSON.parse(readFileSync(new URL(file, root), 'utf8'));
const full = process.env.CE_INBOUND_FULL === '1';

// Keep every profile in the normal run. For large ones span the whole list,
// including both ends. CE_INBOUND_FULL=1 uses every parameter and collision.
function sample(parameters) {
  if (full || parameters.length <= 64) return parameters;
  return Array.from({ length: 64 }, (_, i) => parameters[Math.floor(i * (parameters.length - 1) / 63)]);
}

function endpoints(profile, p) {
  if (p.type === 'text') return ['A', 'B'];
  if (p.type === 'boolean' || p.type === 'momentary') return [0, 1];
  if (p.choices?.length) return [p.choices[0].value, p.choices.at(-1).value];
  // This fixture also exercises 8-bit packed dumps. Its single send is u7.
  if (profile.id === 'test-sysex-synth' && p.id === 'mod.depth') return [0, 127];
  return [p.range?.min ?? 0, p.range?.max ?? 127];
}

test('writable CC and SysEx parameters come back unchanged or explicitly ambiguous', t => {
  let checked = 0, ambiguous = 0;
  const collisions = new Map();
  const files = readdirSync(root).filter(name => name.endsWith('device.json'));
  assert.ok(files.length > 0);
  for (const file of files) {
    const profile = read(file);
    const recipes = new Map(profile.messageRecipes?.map(r => [r.id, r]));
    const writable = profile.parameters.filter(p => p.type !== 'action' && p.access?.canWrite !== false
      && ['cc', 'sysex'].includes(recipes.get(p.messageRecipe)?.kind));
    const selected = sample(writable);
    const index = buildInboundIndex(full ? profile : { ...profile, parameters: selected });
    const compile = createParameterCompiler(profile);
    for (const p of selected) {
      for (const value of new Set(endpoints(profile, p))) {
        const sent = compile({ parameterId: p.id, value });
        const label = `${profile.id} ${p.id} = ${value}: ${sent.hex ?? sent.error}`;
        if (!sent.ok) assert.fail(label);
        const messages = recipes.get(p.messageRecipe).kind === 'cc' ? sent.hex.match(/.. .. ../g) : [sent.hex];
        const values = {};
        let shared = false;
        for (const hex of messages) {
          const hit = decodeInbound(index, hex, values);
          if (hit) {
            if (hit.parameterId !== p.id) assert.fail(`${label} moved ${hit.parameterId}`);
            values[p.id] = hit.value;
          } else {
            const ids = matchInbound(index, hex)?.ambiguous;
            if (ids?.includes(p.id) && new Set(ids).size > 1) {
              shared = true;
              break;
            }
          }
        }
        if (shared) {
          ambiguous++;
          collisions.set(profile.id, (collisions.get(profile.id) ?? 0) + 1);
        } else if (values[p.id] !== value) assert.fail(`${label} read as ${values[p.id]}`);
        else checked++;
      }
    }
  }
  assert.ok(checked > 0);
  t.diagnostic(JSON.stringify(Object.fromEntries(collisions)));
  t.diagnostic(`${files.length} profiles, ${checked} decoded, ${ambiguous} ambiguous`);
});

test('Kronos EXi engines can send identical bytes with different value widths', () => {
  const profile = read('korg-kronos-exi.ceditor-device.json');
  const ids = ['exi1Al1Lfo1.shape', 'exi1Cx3Drawbar.drawbarLevelCurve'];
  const index = buildInboundIndex({ ...profile, parameters: profile.parameters.filter(p => ids.includes(p.id)) });
  const compile = createParameterCompiler(profile);
  const bytes = ids.map(parameterId => compile({ parameterId, value: 0 }).hex);
  assert.equal(bytes[0], bytes[1]);
  assert.deepEqual(new Set(matchInbound(index, bytes[0]).ambiguous), new Set(ids));
  assert.equal(decodeInbound(index, bytes[0]), null);
  const negative = compile({ parameterId: ids[0], value: -1 });
  assert.deepEqual(decodeInbound(index, negative.hex), { parameterId: ids[0], value: -1 });
});

test('the first letter and the complete SH-201 name share an address, not a length', () => {
  const profile = read('roland-sh-201.ceditor-device.json');
  const index = buildInboundIndex(profile);
  const compile = createParameterCompiler(profile);
  for (const [parameterId, value] of [['patch.nameChar01', 65], ['patch.name', 'AB']]) {
    const { hex } = compile({ parameterId, value });
    assert.deepEqual(decodeInbound(index, hex), { parameterId, value });
  }
});

test('the AX-Edge TONE choice is 128 sent as two nibbles', () => {
  const profile = read('roland-ax-edge.ceditor-device.json');
  const parameterId = 'part1.portamentoTime';
  const sent = createParameterCompiler(profile)({ parameterId, value: 'tone' });
  assert.equal(sent.transaction.encodedValueHex, '08 00');
  assert.deepEqual(decodeInbound(buildInboundIndex(profile), sent.hex), { parameterId, value: 128 });
});
