// The Number's and the Range's presets and showcase panels (utils/spinnerPresets.js,
// scripts/componentPanels.js; docs/design/component-presets.md, The Number and the Range): the catalogues,
// what a file of one keeps, the refusal (no room between Min and Max), and the eight panels.
import test from 'node:test';
import assert from 'node:assert/strict';

import { NUMBER_PRESETS, NUMBER_PRESET_GROUPS, RANGE_PRESETS, RANGE_PRESET_GROUPS } from '../src/CE_Application/utils/spinnerPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, spinnerRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { NUMBER_PANELS, RANGE_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { spinnerMotionOf, spinnerMoves } from '../src/CE_Application/utils/spinnerMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const KINDS = [['Number', 'number', NUMBER_PRESETS, NUMBER_PRESET_GROUPS, NUMBER_PANELS], ['Range', 'range', RANGE_PRESETS, RANGE_PRESET_GROUPS, RANGE_PANELS]];

test('the catalogues: four groups in order, 13 presets each, under Number and Range, after the Text input', () => {
  for (const [type, prefix, presets, groups] of KINDS) {
    assert.deepEqual(groups.map((g) => g.id), ['attention', 'count', 'step', 'demo']);
    assert.equal(presets.length, 13, type);
    for (const entry of presets) {
      assert.equal(entry.id, `ce:${prefix}:${entry.slug}`);
      assert.equal(entry.preset.category, type);
      assert.equal(entry.type, type);
      assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
      assert.ok(entry.what.length <= 60, `${type} ${entry.slug}: ${entry.what.length}`);
      if (entry.group !== 'attention') {
        assert.deepEqual(entry.preset.animations, {}, entry.slug);
        const own = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Spinner.'.length), v]));
        assert.ok(Object.keys(entry.preset.fields).every((k) => k.startsWith('Spinner.')) && spinnerMoves(spinnerMotionOf(own)), entry.slug);
      }
    }
  }
  const at = COMPONENT_PRESETS.findIndex((c) => c.component === 'Text input');
  assert.deepEqual(COMPONENT_PRESETS.slice(at, at + 3).map((c) => c.component), ['Text input', 'Number', 'Range']);
});

test('a preset file keeps the spinner\'s own words and switches', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Spinner.demo': 'wander', 'Spinner.oldValue': true, 'Spinner.rangeBar': 'yes', 'Spinner.demo2': 'x' }).fields, { 'Spinner.demo': 'wander', 'Spinner.oldValue': true });
});

test('refused with the reason: a Demo or the bar on a spinner with no room between Min and Max', () => {
  for (const [type, , presets] of KINDS) {
    const tight = createControl(type);
    Object.assign(tight._children.Behavior, { min: 5, max: 5, step: 1 });
    for (const slug of ['count', 'wander', 'bar']) {
      const preset = presets.find((e) => e.slug === slug).preset;
      assert.match(spinnerRefuses(preset, tight), /no room: widen Min to Max/, `${type} ${slug}`);
      assert.equal(spinnerRefuses(preset, createControl(type)), '', `${type} ${slug}`);
    }
    assert.equal(spinnerRefuses(presets.find((e) => e.slug === 'field-flash').preset, tight), '', 'a flash needs no room');
  }
  assert.equal(applyPresetPatch(createControl('Knob'), NUMBER_PRESETS.find((e) => e.slug === 'throw').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels each in four sets, counted by a Demo everywhere but Attention', () => {
  for (const [type, prefix, presets, , panels] of KINDS) {
    assert.deepEqual(panels.map(([id]) => id), ['attention', 'count', 'step', 'demo'].map((g) => `${prefix}-${g}`));
    const sets = panels.map(([, make]) => make().controlSet.id);
    assert.equal(new Set(sets).size, 4, sets.join(', '));
    let worn = 0;
    for (const [id, make] of panels) {
      const panel = make();
      const set = getControlSet(panel.controlSet.id);
      const group = id.slice(prefix.length + 1);
      for (const entry of presets.filter((e) => e.group === group)) {
        const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
        assert.ok(control, `${id}: ${pascal(entry.slug)}`);
        const sp = control._children.Spinner;
        for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(sp[path.slice('Spinner.'.length)], value, `${entry.slug}: ${path}`);
        for (const animation of Object.keys(entry.preset.animations)) {
          assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
        }
        assert.equal(spinnerRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
        assert.equal(sp.demo !== 'off', group !== 'attention', `${entry.slug}: ${sp.demo}`);
        worn += 1;
      }
    }
    assert.equal(worn, 13, type);
  }
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Number or Range panel reads at 4.5:1 on the panel as its set finishes it', () => {
  for (const [, , , , panels] of KINDS) {
    let captions = 0;
    for (const [id, make] of panels) {
      const panel = make();
      const set = getControlSet(panel.controlSet.id);
      const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
      for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
        const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
        assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
        captions += 1;
      }
    }
    assert.equal(captions, 13 * 3 + 2 * 4);
  }
});
