// The Looper's presets and showcase panels (utils/macroPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Looper): the catalogue, what a file of one keeps, the refusals,
// and the five panels, each tile a looper wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { MACRO_PRESETS, MACRO_PRESET_GROUPS } from '../src/CE_Application/utils/macroPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, macroRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { MACRO_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { macroMotionOf, macroMoves } from '../src/CE_Application/utils/macroMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => MACRO_PRESETS.find((e) => e.slug === slug);
const macro = (fields = {}) => {
  const control = createControl('Macro');
  Object.assign(control._children.Macro, fields);
  return control;
};

test('the catalogue: five groups in order, 19 presets under Macro, each surviving its own file, after the Looper', () => {
  assert.deepEqual(MACRO_PRESET_GROUPS.map((g) => g.id), ['attention', 'knob', 'lanes', 'links', 'demo']);
  assert.equal(MACRO_PRESETS.length, 19);
  for (const entry of MACRO_PRESETS) {
    assert.equal(entry.id, `ce:macro:${entry.slug}`);
    assert.equal(entry.preset.category, 'Macro');
    assert.equal(entry.type, 'Macro');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Macro');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Looper', 'after the Looper');
});

test('all but Attention are one setting of the Macro section, none of it the value or its slots', () => {
  for (const entry of MACRO_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Macro.'.length), v]));
    assert.ok(macroMoves(macroMotionOf(fields)), entry.slug);
    assert.ok(!['value', 'slots', 'editable', 'showLanes', 'knobDesign'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it drives`);
  }
  for (const entry of MACRO_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('recall').preset.fields, { 'Macro.demo': 'recall' });
});

test('a preset file keeps only the words and switches the macro knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Macro.demo': 'spin' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Macro.demo': 'wander', 'Macro.wires': 'yes' }).fields, { 'Macro.demo': 'wander' });
  assert.equal(read({ 'Macro.value': 0.5 }), null, 'its value is not a preset\'s to set');
  assert.equal(read({ 'Macro.slots': [] }), null, 'nor what it drives');
});

test('refused with the reason: a hand to let go, the lanes shown, a lane going the other way', () => {
  const refuses = (slug, fields) => macroRefuses(byId(slug).preset, macro(fields));
  assert.match(refuses('value-thrown', { editable: false }), /make it Editable/);
  assert.equal(refuses('value-thrown'), '');
  for (const slug of ['flow', 'cascade', 'reach', 'curve', 'wires', 'end-flash', 'reverse-marks']) {
    assert.match(refuses(slug, { showLanes: false }), /show the Lanes/, slug);
    assert.match(refuses(slug, { slots: [] }), /show the Lanes/, `${slug}: no slots`);
  }
  assert.equal(refuses('reverse-marks'), '', 'the default has a lane going the other way');
  assert.match(refuses('reverse-marks', { slots: [{ depth: 1 }, { depth: 0.5 }] }), /goes with the knob/);
  for (const slug of ['ring-glow', 'ring-ticks', 'trail', 'sweep', 'recall', 'wander', 'pulse']) {
    assert.equal(refuses(slug, { editable: false, showLanes: false }), '', `${slug}: a script or the Demo turns it`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('ring-glow').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a macro wearing its preset, set up to show it', () => {
  assert.deepEqual(MACRO_PANELS.map(([id]) => id), ['macro-attention', 'macro-knob', 'macro-lanes', 'macro-links', 'macro-demo']);
  const sets = MACRO_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of MACRO_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('macro-'.length);
    for (const entry of MACRO_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const m = control._children.Macro;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(m[path.slice('Macro.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(macroRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      if (group === 'attention') assert.equal(m.demo, 'off', `${entry.slug} stands still`);
      else assert.notEqual(m.demo, 'off', `${entry.slug} is turned by a Demo`);
      if (entry.slug === 'value-thrown') assert.equal(m.demo, 'recall', 'the Recall hand lets go');
      if (entry.slug === 'end-flash') assert.equal(m.demo, 'sweep', 'swept end to end, so its lanes reach their ends');
      worn += 1;
    }
  }
  assert.equal(worn, 19);
  for (const [id, make] of MACRO_PANELS) {
    const p = make();
    const controls = new Set(p.controls.map((c) => c._children.Core.name));
    for (const script of p.scripts ?? []) {
      for (const [, name] of script.source.matchAll(/'([A-Z][A-Za-z]+)'/g)) assert.ok(controls.has(name), `${id} ${script.name}: ${name}`);
    }
  }
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Macro panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of MACRO_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 19 * 3, `${captions} captions`);
});
