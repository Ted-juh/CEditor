// The Params tab's helpers: which parameters fill from the centre, and where each one sits.
import test from 'node:test';
import assert from 'node:assert/strict';
import { isBipolarParameter, parameterPlaces, registryStaleAfterState } from '../src/CE_Application/stores/instrumentHost.js';
import { readText } from './support/readText.mjs';

test('two-sided parameters are the ones centred AND named or printed as such', () => {
  assert.equal(isBipolarParameter({ name: 'Pan', defaultValue: 0.5, text: 'C' }), true);
  assert.equal(isBipolarParameter({ name: 'Osc 2', defaultValue: 0.5, text: '+0 st' }), true, 'a printed sign');
  assert.equal(isBipolarParameter({ name: 'Width', defaultValue: 0.5, text: '50%' }), true, 'a two-sided name');
  assert.equal(isBipolarParameter({ name: 'Cutoff', defaultValue: 0.5, text: '1.2 kHz' }), false,
    'a cutoff that happens to start in the middle is not two-sided');
  assert.equal(isBipolarParameter({ name: 'Pan', defaultValue: 0, text: 'L50' }), false, 'not centred by default');
});

test('each parameter lists the pages, knobs and macros it sits on', () => {
  const state = { rack: {
    pages: [{ name: 'Page 1', slots: [
      { assigned: true, partId: 'p1', parameterId: 'cutoff', kind: 'encoder', index: 2 },
      { assigned: true, partId: 'p1', parameterId: 'res', kind: 'pad', index: 0 },
      { assigned: true, partId: 'p2', parameterId: 'cutoff', kind: 'encoder', index: 0 },
    ] }],
    macros: [{ name: 'Bright', targets: [{ targetId: 'p1', parameterId: 'cutoff' }] }],
  } };
  const places = parameterPlaces(state, 'p1');
  assert.deepEqual(places.get('cutoff'), ['Page 1 · knob 3', 'Macro Bright']);
  assert.deepEqual(places.get('res'), ['Page 1 · pad 1']);
  assert.equal(places.has('wave'), false);
});

// A hardware part gets its parameters from an imported device profile. The first one made for the
// AMYboard (2026-12-15) imported, Auto pages built its pages, and the Controller's parameter column
// stayed empty: the list on screen was the one asked for before the import, and the column showed
// nothing at all for a part without a plug-in.
test('a new device profile on the part whose list is shown asks for the list again', () => {
  const state = (profile, other = '') => ({ rack: { parts: [
    { partId: 'hw', hardware: true, panelProfileName: profile },
    { partId: 'p2', hardware: true, panelProfileName: other },
  ] } });
  assert.equal(registryStaleAfterState(state(''), state('Shorepine AMYboard'), 'hw'), 'hw', 'a profile imported');
  assert.equal(registryStaleAfterState(state('A'), state('B'), 'hw'), 'hw', 'another one in its place');
  assert.equal(registryStaleAfterState(state('A'), state('A'), 'hw'), '', 'the same profile: the list holds');
  assert.equal(registryStaleAfterState(state('A'), state('A', 'B'), 'hw'), '', 'another part\'s profile is not this list');
  assert.equal(registryStaleAfterState(state('A'), state('B'), ''), '', 'no list on screen');
  assert.equal(registryStaleAfterState(state('A'), { rack: { parts: [] } }, 'hw'), '', 'the part gone');
  assert.equal(registryStaleAfterState(undefined, state('A'), 'hw'), 'hw', 'no state before');
});

test('the Controller lists a hardware part\'s parameters once it has a device profile', () => {
  const source = readText(new URL('../src/CE_Application/sections/HostSurfacePanel.svelte', import.meta.url));
  assert.match(source, /\{#if !focusedPart\?\.hasInstrument && !focusedPart\?\.panelProfileName\}\s*<div class="empty-hint">/,
    'the empty hint is for a part with neither an instrument nor a profile');
  const store = readText(new URL('../src/CE_Application/stores/instrumentHost.js', import.meta.url));
  assert.match(store, /registryStaleAfterState\(get\(hostState\), next, get\(hostParameters\)\.partId\);\s*hostState\.set\(next\);\s*if \(refresh\) requestParameters\(refresh\);/,
    'a state from the host is checked before it replaces the one it is compared with');
});
