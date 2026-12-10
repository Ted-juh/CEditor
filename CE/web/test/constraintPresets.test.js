// The Constraint's presets and showcase panels (utils/constraintPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Constraint): the catalogue, what a file of one keeps, the refusals,
// and the four panels, each tile a cell wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { CONSTRAINT_PRESETS, CONSTRAINT_PRESET_GROUPS } from '../src/CE_Application/utils/constraintPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, constraintRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { CONSTRAINT_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { constraintMotionOf, constraintMoves } from '../src/CE_Application/utils/constraintMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => CONSTRAINT_PRESETS.find((e) => e.slug === slug);
const cell = (fields = {}) => {
  const control = createControl('Constraint');
  Object.assign(control._children.Constraint, fields);
  return control;
};

test('the catalogue: four groups in order, 14 presets under Constraint, each surviving its own file, after the Split Zone', () => {
  assert.deepEqual(CONSTRAINT_PRESET_GROUPS.map((g) => g.id), ['attention', 'rule', 'bars', 'demo']);
  assert.equal(CONSTRAINT_PRESETS.length, 14);
  for (const entry of CONSTRAINT_PRESETS) {
    assert.equal(entry.id, `ce:constraint:${entry.slug}`);
    assert.equal(entry.preset.category, 'Constraint');
    assert.equal(entry.type, 'Constraint');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Constraint');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'SplitZone', 'after the Split Zone');
});

test('all but Attention are one setting of the Constraint section, none of it the rule or the members', () => {
  for (const entry of CONSTRAINT_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Constraint.'.length), v]));
    assert.ok(constraintMoves(constraintMotionOf(fields)), entry.slug);
    assert.ok(!['mode', 'members', 'minGap', 'editable', 'showValues', 'showBadge'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it sends`);
  }
  for (const entry of CONSTRAINT_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('cycle').preset.fields, { 'Constraint.demo': 'cycle' });
});

test('a preset file keeps only the words and switches the cell knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Constraint.demo': 'shake' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Constraint.demo': 'drag', 'Constraint.ghosts': 'yes' }).fields, { 'Constraint.demo': 'drag' });
  assert.equal(read({ 'Constraint.mode': 'order' }), null, 'the rule is not a preset\'s to set');
});

test('refused with the reason: a rule linking two members, a sum for the stack', () => {
  const refuses = (slug, fields) => constraintRefuses(byId(slug).preset, cell(fields));
  for (const slug of ['push', 'chain-pulse', 'badge-flash']) {
    assert.match(refuses(slug, { mode: 'free' }), /links nothing: set a Mode other than Free/, slug);
    assert.match(refuses(slug, { members: [{ id: 'a', label: 'A', value: 0.5 }] }), /one member/, slug);
    for (const mode of ['sum', 'order', 'ratio', 'mirror']) assert.equal(refuses(slug, { mode }), '', `${slug}: ${mode}`);
  }
  assert.match(refuses('stack', { mode: 'order' }), /not a sum: set the Mode to Sum/);
  assert.equal(refuses('stack'), '');
  for (const slug of ['ghosts', 'glow', 'deltas', 'drag', 'cycle', 'pulse']) assert.equal(refuses(slug, { mode: 'free' }), '', `${slug}: plays as it is`);
  assert.equal(applyPresetPatch(createControl('Knob'), byId('push').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, each tile a cell wearing its preset under a rule, its bars taken by a Demo', () => {
  assert.deepEqual(CONSTRAINT_PANELS.map(([id]) => id), ['constraint-attention', 'constraint-rule', 'constraint-bars', 'constraint-demo']);
  const sets = CONSTRAINT_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of CONSTRAINT_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('constraint-'.length);
    const rules = new Set();
    for (const entry of CONSTRAINT_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const c = control._children.Constraint;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(c[path.slice('Constraint.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(constraintRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.ok(['sum', 'order', 'ratio', 'mirror'].includes(c.mode), `${entry.slug}: a rule`);
      if (group === 'attention') assert.equal(c.demo, 'off');
      else if (group !== 'demo') assert.equal(c.demo, 'cycle', `${entry.slug}: a Demo takes its bars`);
      rules.add(c.mode);
      worn += 1;
    }
    assert.ok(rules.size >= 2, `${id}: more than one rule shown`);
  }
  assert.equal(byId('stack') && CONSTRAINT_PANELS[1][1]().controls.find((c) => c._children.Core.name === 'Stack')._children.Constraint.mode, 'sum', 'the stack under a sum');
  assert.equal(worn, 14);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Constraint panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of CONSTRAINT_PANELS) {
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
