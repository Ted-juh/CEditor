// The Numpad's presets and showcase panels (utils/numpadPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Numpad): the catalogue, what a file of one keeps, the refusals,
// and the four panels, each tile a pad wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { NUMPAD_PRESETS, NUMPAD_PRESET_GROUPS } from '../src/CE_Application/utils/numpadPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, numpadRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { NUMPAD_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { numpadMotionOf, numpadMoves } from '../src/CE_Application/utils/numpadMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => NUMPAD_PRESETS.find((e) => e.slug === slug);
const pad = (fields = {}) => {
  const control = createControl('Numpad');
  Object.assign(control._children.Numpad, fields);
  return control;
};

test('the catalogue: four groups in order, 14 presets under Numpad, each surviving its own file, after the Constraint', () => {
  assert.deepEqual(NUMPAD_PRESET_GROUPS.map((g) => g.id), ['attention', 'keys', 'display', 'demo']);
  assert.equal(NUMPAD_PRESETS.length, 14);
  for (const entry of NUMPAD_PRESETS) {
    assert.equal(entry.id, `ce:numpad:${entry.slug}`);
    assert.equal(entry.preset.category, 'Numpad');
    assert.equal(entry.type, 'Numpad');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Numpad');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Constraint', 'after the Constraint');
});

test('all but Attention are one setting of the Numpad section, none of it the range or the entry rules', () => {
  for (const entry of NUMPAD_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Numpad.'.length), v]));
    assert.ok(numpadMoves(numpadMotionOf(fields)), entry.slug);
    assert.ok(!['min', 'max', 'digits', 'commitOnLength', 'displayOffset', 'placeholder', 'editable', 'showDisplay'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it sends`);
  }
  for (const entry of NUMPAD_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('mistype').preset.fields, { 'Numpad.demo': 'mistype' });
});

test('a preset file keeps only the words and switches the pad knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Numpad.demo': 'dial' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Numpad.demo': 'type', 'Numpad.cursor': 'yes' }).fields, { 'Numpad.demo': 'type' });
  assert.equal(read({ 'Numpad.max': 99 }), null, 'its range is not a preset\'s to set');
});

test('refused with the reason: presses, the readout shown, the value shown after Enter', () => {
  const refuses = (slug, fields) => numpadRefuses(byId(slug).preset, pad(fields));
  for (const slug of ['press-flash', 'ripple', 'digit-flight', 'cursor', 'commit-flash', 'roll']) {
    assert.match(refuses(slug, { editable: false }), /takes no presses/, slug);
    assert.equal(refuses(slug, { editable: false, demo: 'type' }), '', `${slug}: its Demo types`);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['digit-flight', 'cursor', 'commit-flash', 'roll', 'range']) assert.match(refuses(slug, { showDisplay: false }), /show the Display/, slug);
  assert.match(refuses('roll', { placeholder: 'blank' }), /goes blank after Enter/);
  for (const slug of ['type', 'mistype', 'pulse']) assert.equal(refuses(slug, { editable: false, showDisplay: false }), '', `${slug}: plays as it is`);
  assert.equal(applyPresetPatch(createControl('Knob'), byId('cursor').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, each tile a pad wearing its preset, typing by a Demo over a range of its own', () => {
  assert.deepEqual(NUMPAD_PANELS.map(([id]) => id), ['numpad-attention', 'numpad-keys', 'numpad-display', 'numpad-demo']);
  const sets = NUMPAD_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of NUMPAD_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('numpad-'.length);
    const ranges = new Set();
    for (const entry of NUMPAD_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const p = control._children.Numpad;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(p[path.slice('Numpad.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(numpadRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      if (group === 'attention') assert.equal(p.demo, 'off');
      else if (group !== 'demo') assert.equal(p.demo, 'type', `${entry.slug}: a Demo types`);
      ranges.add(p.max);
      worn += 1;
    }
    assert.equal(ranges.size, NUMPAD_PRESETS.filter((e) => e.group === group).length, `${id}: no two over one range`);
  }
  assert.equal(worn, 14);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Numpad panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of NUMPAD_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 14 * 3, `${captions} captions`);
});
