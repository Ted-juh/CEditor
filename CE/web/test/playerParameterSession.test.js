import test from 'node:test';
import { readFileSync } from 'node:fs';
import { flatControls } from '../src/CE_Application/utils/containment.js';
import { syncCustomArpeggiatorValues } from '../src/CE_Application/utils/customComponentArpeggiator.js';
import { paramEvents } from '../src/CE_Application/utils/playerParamEvents.js';
import assert from 'node:assert/strict';
import { choiceValueAt } from '../src/CE_Application/utils/exportParameters.js';
import { choiceParameterForControl, controlParamValue, hostValuePatch, hostParameterLeaf, isValueChannel } from '../src/CE_Application/utils/playerParameterSession.js';

test('host automation wins over a slider drag that left its role-specific override set', () => {
  const session = {
    currentValueOverrideEnabled: true,
    currentValueOverride: 18,
    valueOverrideEnabled: true,
    valueOverride: 73,
  };
  assert.equal(controlParamValue(session, 'value'), 73);
});

test('index-mode host choices round-trip non-numeric row values', () => {
  const control = { _children: { Value: { rows: [
    { internalValue: 'sine' },
    { isHeader: true, displayText: 'Waves' },
    { internalValue: 'square' },
  ] } } };
  const param = choiceParameterForControl({ valueKind: 'choice', choiceMode: 'index' }, control);
  assert.equal(controlParamValue({ valueOverrideEnabled: true, valueOverride: 'square' }, 'value', param), 1);
  assert.equal(choiceValueAt(param, 0), 'sine');
  assert.equal(choiceValueAt(param, 1), 'square');
  const legacyNamed = { choiceMode: 'value', choiceValues: ['a', 'b'] };
  assert.equal(choiceParameterForControl(legacyNamed, control), legacyNamed);
});

test('a boolean host parameter reads the toggle state', () => {
  assert.deepEqual(hostValuePatch({ valueKind: 'bool', leaf: 'value' }, 1, 1, {}),
    { checked: true, mixed: false, valueOverrideEnabled: false });
  assert.equal(controlParamValue({ checked: true, valueOverrideEnabled: false }, 'value'), 1);
  assert.equal(controlParamValue({ checked: false, valueOverrideEnabled: false }, 'value'), 0);
});

test('an export parameter addresses its control\'s value even when the control name has dots', () => {
  // Every generated GAIA control is named like this. Splitting at the first dot addressed
  // "filter.cutoff.value", so the host and the control never met.
  assert.equal(hostParameterLeaf({ controlName: 'tone1.filter.cutoff', path: 'tone1.filter.cutoff.value' }), 'value');
  assert.equal(hostParameterLeaf({ controlName: 'arp', path: 'arp.rate' }), 'rate');
  assert.equal(hostParameterLeaf({ controlName: 'pad.x', path: 'pad.x.position.x' }), 'position.x');
  assert.equal(hostParameterLeaf({ path: 'cutoff.value' }), 'value', 'no control name: the old reading');
  assert.equal(hostParameterLeaf({ controlName: 'knob', path: 'knob' }), 'value');
});


test('a custom component channel called "value" is read and written as that channel', () => {
  const knob = { _children: { ValueChannels: { _children: { value: { name: 'value', max: 127 }, _removed: ['mainValue'] } } } };
  const param = { path: 'tone1_filter_cutoff.value', controlName: 'tone1_filter_cutoff' };
  const leaf = hostParameterLeaf(param);
  const channel = isValueChannel(knob, leaf);
  assert.equal(channel, true);
  assert.equal(isValueChannel({ _children: {} }, 'value'), false);
  assert.equal(isValueChannel(knob, '_removed'), false);
  assert.deepEqual(hostValuePatch({ leaf, channel }, 127, 127, {}), { customValues: { value: 127 } });
  assert.equal(controlParamValue({ customValues: { value: 64 } }, leaf, null, null, channel), 64);
});

test('opening an arpeggiator never binds derived grid outputs for two-way host sync', () => {
  const grid = { _children: { Designer: { arpeggiator: { enabled: true } } } };
  for (const leaf of ['arpGate', 'arpNote', 'arpVelocity', 'arpCurrentStep', 'arpStepCount', 'arpPattern']) {
    const param = { controlName: 'arp_pattern_grid', path: 'arp_pattern_grid.' + leaf };
    assert.equal(hostParameterLeaf(param, grid), null);
    assert.equal(hostParameterLeaf(param, {}), leaf);
  }
  assert.equal(hostParameterLeaf({ path: 'grid.arpEndStep' }, grid), 'arpEndStep');
});

test('the saved GAIA grid can publish its first step without editing the project', () => {
  const file = new URL('../../panels/Roland GAIA SH-01.conspire', import.meta.url);
  const panel = JSON.parse(readFileSync(file, 'utf8'));
  const grid = flatControls(panel.controls).find(c => c._children.Core.name === 'arp_pattern_grid');
  const customValues = syncCustomArpeggiatorValues(grid, {});
  assert.deepEqual([customValues.arpGate, customValues.arpNote, customValues.arpVelocity], [true, 60, 112]);
  const map = {}, lastParamValue = {};
  for (const param of panel.exportParameters.filter(p => p.controlName === 'arp_pattern_grid')) {
    lastParamValue[param.id] = param.defaultValue;
    const leaf = hostParameterLeaf(param, grid);
    if (leaf !== null) map[param.id] = { controlId: 'grid', leaf };
  }
  assert.equal(lastParamValue['arp_pattern_grid.arpNote'], 0);
  assert.deepEqual(paramEvents({ grid: { customValues } }, map, {
    ready: true, lastParamValue, openGestures: new Set(),
    valueOf: (session, entry) => controlParamValue(session, entry.leaf),
  }), []);
});
