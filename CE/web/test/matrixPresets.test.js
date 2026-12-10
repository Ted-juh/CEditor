// The Matrix's presets and showcase panels (utils/matrixPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Matrix): the catalogue, what a file of one keeps, the refusals,
// and the four panels, each tile a matrix wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { MATRIX_PRESETS, MATRIX_PRESET_GROUPS } from '../src/CE_Application/utils/matrixPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, matrixRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { MATRIX_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { matrixMotionOf, matrixMoves } from '../src/CE_Application/utils/matrixMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => MATRIX_PRESETS.find((e) => e.slug === slug);
const matrix = (fields = {}) => {
  const control = createControl('Matrix');
  Object.assign(control._children.Matrix, fields);
  return control;
};

test('the catalogue: four groups in order, 14 presets under Matrix, each surviving its own file, after the Transport', () => {
  assert.deepEqual(MATRIX_PRESET_GROUPS.map((g) => g.id), ['attention', 'routes', 'hand', 'demo']);
  assert.equal(MATRIX_PRESETS.length, 14);
  for (const entry of MATRIX_PRESETS) {
    assert.equal(entry.id, `ce:matrix:${entry.slug}`);
    assert.equal(entry.preset.category, 'Matrix');
    assert.equal(entry.type, 'Matrix');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Matrix');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Transport', 'after the Transport');
});

test('all but Attention are one setting of the Matrix section, none of it an amount', () => {
  for (const entry of MATRIX_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Matrix.'.length), v]));
    assert.ok(matrixMoves(matrixMotionOf(fields)), entry.slug);
    assert.ok(!['amounts', 'rows', 'cols', 'bipolar', 'step', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it routes`);
  }
  for (const entry of MATRIX_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('patch').preset.fields, { 'Matrix.demo': 'patch' });
});

test('a preset file keeps only the words and switches the matrix knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Matrix.demo': 'wobble' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Matrix.demo': 'sweep', 'Matrix.cellGlow': 'yes' }).fields, { 'Matrix.demo': 'sweep' });
  assert.equal(read({ 'Matrix.amounts': [1, 0, 0, 1] }), null, 'its routes are not a preset\'s to set');
  assert.equal(read({ 'Matrix.editable': false }), null, 'nor whether a hand may change them');
});

test('refused with the reason: a hand to play under, labels to sit beside', () => {
  const refuses = (slug, fields) => matrixRefuses(byId(slug).preset, matrix(fields));
  for (const slug of ['value-thrown', 'active-halo']) {
    assert.match(refuses(slug, { editable: false }), /make it Editable/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['destination-sum', 'source-pulse']) {
    assert.match(refuses(slug, { showLabels: false }), /show the Labels/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['route-pulse', 'cell-glow', 'change-flash', 'sweep', 'patch', 'pulse']) {
    assert.equal(refuses(slug, { editable: false, showLabels: false }), '', `${slug}: a script, the synth or the Demo moves it`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('cell-glow').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, each tile a matrix wearing its preset, set up to show it', () => {
  assert.deepEqual(MATRIX_PANELS.map(([id]) => id), ['matrix-attention', 'matrix-routes', 'matrix-hand', 'matrix-demo']);
  const sets = MATRIX_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of MATRIX_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('matrix-'.length);
    for (const entry of MATRIX_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const m = control._children.Matrix;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(m[path.slice('Matrix.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(matrixRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      if (group === 'attention') assert.equal(m.demo, 'off', `${entry.slug} stands still`);
      if (entry.slug === 'change-flash') assert.equal(m.demo, 'off', 'set from outside, by the script, not the Demo');
      if (['value-thrown', 'active-halo'].includes(entry.slug)) assert.equal(m.demo, 'patch', `${entry.slug}: the Demo's hand plays it`);
      if (group !== 'attention' && entry.slug !== 'change-flash') assert.ok(m.amounts.some((a) => a !== 0) || m.demo === 'patch', `${entry.slug} has routes to show`);
      worn += 1;
    }
  }
  assert.equal(worn, 14);
  for (const [id, make] of MATRIX_PANELS) {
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

test('every caption on a Matrix panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of MATRIX_PANELS) {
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
