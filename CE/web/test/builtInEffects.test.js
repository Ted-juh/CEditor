import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import {
  BUILT_IN_EFFECTS, builtInParameters, builtInText, compressedDb, delayEchoes, eqDb, normalisedValue, realValue, realValues,
} from '../src/CE_Application/utils/builtInEffects.js';
import { effectKindOf, effectKindsIn } from '../src/CE_Application/utils/effectKinds.js';

test("the page's table of HoSTage's own effects is the one the sound uses", () => {
  const source = readFileSync(new URL('../../hostage/src/BuiltInEffects.cpp', import.meta.url), 'utf8');
  const number = (text) => Number(text.replace('f', ''));
  const rows = [...source.matchAll(/\{ "(\w+)",\s+"([^"]+)",\s+"([^"]+)",\s*Scale::(\w+),\s*([-\d.f]+), ([-\d.f]+), ([-\d.f]+), "([^"]*)"(?:, OffAt::(\w+))?/g)]
    .map(([, id, name, group, scale, low, high, normal, unit, off]) =>
      [id, name, group, scale === 'logarithmic' ? 'log' : scale, number(low), number(high), number(normal), unit, off === 'never' ? '' : off ?? '']);
  const own = Object.values(BUILT_IN_EFFECTS).flatMap((effect) => effect.settings)
    .map((s) => [s.id, s.name, s.group, s.scale, s.low, s.high, s.normal, s.unit, s.off ?? '']);
  assert.deepEqual(own, rows);
});

test('a setting goes to its own unit and back, and its text names what is off', () => {
  for (const [ceId, effect] of Object.entries(BUILT_IN_EFFECTS))
    for (const [i, p] of builtInParameters(ceId).entries())
      assert.ok(Math.abs(realValue(effect.settings[i], p.value) - effect.settings[i].normal) < 1e-6, `${effect.name} ${p.name}`);
  assert.equal(builtInText('hostage.builtin.eq', 'lowcut', 0), 'Off');
  assert.equal(builtInText('hostage.builtin.eq', 'highcut', 1), 'Off');
  assert.equal(builtInText('hostage.builtin.eq', 'mid1db', 0.5), '+0.0 dB');
  assert.equal(builtInText('hostage.builtin.delay', 'note', 3 / 7), '1/8 dotted');
});

test('the pictures follow the settings', () => {
  const eq = realValues('hostage.builtin.eq', []);
  assert.ok(Math.abs(eqDb(eq, 1000)) < 1e-9, 'a flat EQ draws a flat line');
  assert.ok(Math.abs(eqDb({ ...eq, mid1db: 9 }, eq.mid1hz) - 9) < 1e-6, 'a bell reaches its own height');
  assert.ok(Math.abs(eqDb({ ...eq, lowdb: 6 }, 1) - 6) < 0.01, 'a low shelf lifts what is far below it');
  assert.ok(Math.abs(eqDb({ ...eq, highdb: 6 }, 1e6) - 6) < 0.01, 'and a high shelf what is far above');
  const squeeze = realValues('hostage.builtin.compressor', []);
  assert.equal(compressedDb(squeeze, -60), -60);
  assert.equal(compressedDb(squeeze, 0), -15);
  const delay = realValues('hostage.builtin.delay', []);
  assert.equal(delayEchoes(delay, 120)[0].at, 0.375);
  assert.deepEqual(delayEchoes({ ...delay, pingpong: 1 }, 120).slice(0, 2).map((e) => e.side), ['left', 'right']);
});

test('an effect is sorted by what its format says of it, else by its name', () => {
  assert.equal(effectKindOf({ name: 'Raum', category: 'Fx|Reverb' }), 'reverb');
  assert.equal(effectKindOf({ name: 'X', category: 'Fx|audio-effect|equalizer|stereo' }), 'eq');
  assert.equal(effectKindOf({ name: 'X', category: 'Fx|Plugin|CompressorPlugin' }), 'dynamics');
  assert.equal(effectKindOf({ name: 'Pro-Q 3 EQ', category: 'Fx' }), 'eq');
  assert.equal(effectKindOf({ name: 'Transfigure', category: 'Fx' }), 'other');
  assert.deepEqual(effectKindsIn([{ name: 'A Reverb' }, { name: 'B Verb' }, { name: 'Odd' }, { name: 'Tape Delay' }]),
    [{ id: 'reverb', label: 'Reverb', count: 2 }, { id: 'delay', label: 'Delay', count: 1 }, { id: 'other', label: 'Other', count: 1 }]);
});

test('an EQ or parametric class from LV2 is not taken for something else', () => {
  assert.equal(effectKindOf({ name: 'X', category: 'Fx|ParaEQPlugin' }), 'eq');
  assert.equal(effectKindOf({ name: 'X', category: 'Fx|DelayPlugin' }), 'delay');
  assert.equal(effectKindOf({ name: 'X', category: 'Fx|LimiterPlugin' }), 'dynamics');
});
