import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { parameterValueWidth } from '../src/CE_Application/stores/deviceProfileLocalEngine.js';

const folder = new URL('../../profiles/test/', import.meta.url);

// Compare wire addresses, never recipe names. A fine CC can arrive on its own.
// Keep channel variables symbolic: two different roles can be split by the user.
function addresses(profile, p, recipe) {
  if (recipe?.kind === 'cc') {
    return [recipe.controller, recipe.lsbController].filter(Number.isInteger)
      .map(cc => `CC ${cc} ${recipe.channel ?? '$channel'}`);
  }
  if (recipe?.kind !== 'sysex' || !Array.isArray(recipe.template)) return [];
  const bytes = recipe.template.flatMap(token => {
    if (token === '$address') return String(p.address ?? '').split(/\s+/);
    if (token === '$encodedValue') return Array(parameterValueWidth(p)).fill('*');
    return [token];
  });
  // EXi Parameter Change uses a five-byte ID and a three-byte value. Shorter
  // choices pad the value with zeroes, so they overlap the signed values too.
  if (['korg-kronos-exi', 'korg-nautilus-exi'].includes(profile.id)) {
    const start = bytes.indexOf('43') + 1;
    if (start && ['0B', '0C'].includes(bytes[start])) return ['EXi ' + bytes.slice(start, start + 5).join(' ')];
  }
  return [bytes.join(' ')];
}

function shared(profile) {
  const recipes = new Map(profile.messageRecipes?.map(r => [r.id, r]));
  const groups = new Map();
  for (const p of profile.parameters) {
    if (p.type === 'action' || p.access?.canWrite === false) continue;
    for (const key of addresses(profile, p, recipes.get(p.messageRecipe))) {
      if (!groups.has(key)) groups.set(key, new Set());
      groups.get(key).add(p.id);
    }
  }
  return [...groups].filter(([, ids]) => ids.size > 1)
    .map(([key, ids]) => [profile.id, key, ...[...ids].sort()].join('\t')).sort();
}

const actual = readdirSync(folder).filter(f => f.endsWith('.ceditor-device.json')).sort()
  .flatMap(file => shared(JSON.parse(readFileSync(new URL(file, folder), 'utf8'))));

// The manual tables are identical for the two models and both slots. Store
// each row once, but compare all four independently, including every ID.
function expand(line) {
  const [model, address, ...names] = line.split('\t');
  if (model !== 'EXi') return [line];
  return ['korg-kronos-exi', 'korg-nautilus-exi'].flatMap(id =>
    ['0B', '0C'].map((slot, i) =>
      [id, `EXi ${slot} ${address}`, ...names.map(name => `exi${i + 1}${name}`)].join('\t')));
}

test('every shared CC or SysEx address has the reviewed set of parameters', t => {
  const table = readFileSync(new URL('./fixtures/sharedMessages.tsv', import.meta.url), 'utf8');
  const expected = new Set(table.split(/\r?\n/).filter(line => line && !line.startsWith('#')).flatMap(expand));
  for (const row of actual) assert.ok(expected.delete(row), `Unreviewed sharing: ${row}`);
  assert.equal(expected.size, 0, `Stale sharing: ${expected.values().next().value}`);
  t.diagnostic(`${actual.length} shared addresses`);
});
