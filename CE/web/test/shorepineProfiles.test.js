/**
 * The Shorepine AMYboard profile: generated from the list of MIDI CC mappings the firmware's default
 * patch is made from (AMY's amy/headers.py, at a commit) by tools/profiles/shorepine/, and checked
 * here that what is committed is what the generator makes, that the app's validator finds nothing
 * wrong, and that every parameter is the controller its row prints.
 *
 * The reader is checked on a list made by hand: a row, a command with commas of its own, a line that
 * is not a row, another list beside it.
 */

import test from 'node:test';
import assert from 'node:assert/strict';

import { readText } from './support/readText.mjs';
import { readCcDefs } from '../../../tools/profiles/shorepine/read-amy-headers.mjs';
import { describe, nameOf } from '../../../tools/profiles/shorepine/build-shorepine-profile.mjs';
import { SYNTHS, build } from '../../../tools/profiles/shorepine/make-profiles.mjs';
import { localCompileParameter, validateLocalProfileSource } from '../src/CE_Application/stores/deviceProfileLocalEngine.js';

test('a list of ic commands: each row its controller, mapping, command and comment, as printed', () => {
  const text = [
    'other_defs = [',
    "    'ic1,0,0,1,0,x%vZ',   # not this list",
    ']',
    '',
    'amyboard_patch_cc_defs = [',
    "    'ic74,1,20,8000,0,i%iv0F%vZ',                      # VCF freq",
    '    # a remark between rows',
    "    'ic77,1,0,4,0.001,i%iv2f,,,,,%vZi%iv3f,,,,,%vZ',   # LFO -> osc A/B depth",
    "    'ic7,1,0.001,7,0.1,i%iiV%vZ'                       # channel level (per-instrument level, iV)",
    ']',
    "after = ['ic9,0,0,1,0,y%vZ']  # nor this",
  ].join('\n');
  const rows = readCcDefs(text, 'amyboard_patch_cc_defs');
  assert.deepEqual(rows.map((r) => [r.line, r.cc]), [[6, '74'], [8, '77'], [9, '7']]);
  assert.deepEqual(rows[0], { line: 6, cc: '74', log: '1', min: '20', max: '8000', offset: '0', command: 'i%iv0F%vZ', name: 'VCF freq' });
  assert.equal(rows[1].command, 'i%iv2f,,,,,%vZi%iv3f,,,,,%vZ');
  assert.deepEqual(readCcDefs(text, 'missing'), []);
});

test('a comment with a bracket is a name and an aside; the mapping is said as printed', () => {
  assert.deepEqual(nameOf('channel level (per-instrument level, iV)'), { name: 'channel level', aside: 'per-instrument level, iV' });
  assert.deepEqual(nameOf('VCF freq'), { name: 'VCF freq', aside: '' });
  assert.equal(describe({ cc: '75', log: '1', min: '0', max: '2000', offset: '50', command: 'i%iv0A,1,%v,,,0Z', name: 'ADSR decay' }), 'CC 75. The patch maps 0 - 127 onto 0 - 2000, logarithmic, offset 50, and runs `i%iv0A,1,%v,,,0Z`.');
  assert.equal(describe({ cc: '94', log: '0', min: '0', max: '2', offset: '0', command: 'M%vZ', name: 'echo level' }), 'CC 94. The patch maps 0 - 127 onto 0 - 2, and runs `M%vZ`.');
});

const BUILT = await Promise.all(SYNTHS.map((name) => build(name)));
const hex = (bytes) => bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
const lines = (compiled) => compiled.transaction.messages.flatMap((m) => Array.from({ length: m.bytes.length / 3 }, (u, i) => hex(m.bytes.slice(i * 3, i * 3 + 3)))).join('\n');

for (const { name, profile, text, out, data } of BUILT) {
  test(`${profile.id}: the committed profile is what the generator makes`, () => {
    assert.equal(readText(out), text, `stale — run: node tools/profiles/shorepine/make-profiles.mjs ${name}`);
  });

  test(`${profile.id}: the app's own validator finds nothing wrong`, () => {
    const errors = (validateLocalProfileSource(profile.id, text).validation ?? []).filter((v) => v.level === 'error');
    assert.deepEqual(errors, []);
  });

  test(`${profile.id}: every row is a parameter, its controller at both ends, each controller once, each sourced to its line`, () => {
    assert.equal(profile.parameters.length, data.rows.length);
    const sent = new Set();
    for (const row of data.rows) {
      const p = profile.parameters.find((x) => x.source.line === row.line);
      assert.ok(p, `line ${row.line}`);
      assert.equal(p.name, nameOf(row.name).name);
      assert.equal(p.source.table, row.table);
      const r = profile.messageRecipes.find((x) => x.id === p.messageRecipe);
      assert.equal(r.controller, Number(row.cc));
      assert.ok(!sent.has(r.controller), `CC ${r.controller} twice`);
      sent.add(r.controller);
      for (const value of [0, 127]) assert.equal(lines(localCompileParameter(profile, { parameterId: p.id, value })), hex([0xb0, r.controller, value]), `${p.id} = ${value}`);
    }
    for (const t of profile.tests) assert.equal(lines(localCompileParameter(profile, { parameterId: t.parameter, value: t.value })), t.expectedHex, t.name);
  });

  test(`${profile.id}: the source is Shorepine's own file at a commit, and nobody has tried it on an instrument`, () => {
    assert.equal(profile.manufacturer, 'Shorepine Sound Systems');
    assert.equal(profile.coverage.verifiedOnHardware, false);
    for (const source of data.sources) {
      assert.match(source.url, new RegExp(`shorepine/amy/${source.commit}/`));
      assert.ok(profile.sources.some((s) => s.notes.includes(`sha256 ${source.sha256}`) && s.notes.includes(source.url)));
    }
  });
}

test('the AMYboard: the default patch\'s twelve controllers, the filter on 74, on another channel when the variable says', () => {
  const { profile } = BUILT.find((b) => b.profile.id === 'shorepine-amyboard');
  assert.equal(profile.parameters.length, 12);
  const cutoff = profile.parameters.find((p) => p.name === 'VCF freq');
  assert.equal(cutoff.group, 'VCF');
  assert.equal(lines(localCompileParameter(profile, { parameterId: cutoff.id, value: 64 })), 'B0 4A 40');
  assert.equal(lines(localCompileParameter({ ...profile, variables: { channel: 4 } }, { parameterId: cutoff.id, value: 64 })), 'B3 4A 40');
  assert.deepEqual([...new Set(profile.parameters.map((p) => p.group))], ['Synth', 'VCF', 'LFO', 'Effects', 'ADSR']);
});
