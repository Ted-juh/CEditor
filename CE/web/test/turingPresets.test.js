// The Looper's presets and showcase panels (utils/turingPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Looper): the catalogue, what a file of one keeps, the refusals,
// and the five panels, each tile a looper wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { TURING_PRESETS, TURING_PRESET_GROUPS } from '../src/CE_Application/utils/turingPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, turingRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { TURING_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { turingMotionOf, turingMoves } from '../src/CE_Application/utils/turingMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => TURING_PRESETS.find((e) => e.slug === slug);
const turing = (fields = {}) => {
  const control = createControl('Turing');
  Object.assign(control._children.Turing, fields);
  return control;
};

test('the catalogue: five groups in order, 18 presets under Turing machine, each surviving its own file, after the Macro', () => {
  assert.deepEqual(TURING_PRESET_GROUPS.map((g) => g.id), ['attention', 'step', 'chance', 'gate', 'demo']);
  assert.equal(TURING_PRESETS.length, 18);
  for (const entry of TURING_PRESETS) {
    assert.equal(entry.id, `ce:turing:${entry.slug}`);
    assert.equal(entry.preset.category, 'Turing machine');
    assert.equal(entry.type, 'Turing');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Turing machine');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Macro', 'after the Macro');
});

test('all but Attention are one setting of the Turing section, none of it the register or its clock', () => {
  for (const entry of TURING_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Turing.'.length), v]));
    assert.ok(turingMoves(turingMotionOf(fields)), entry.slug);
    assert.ok(!['steps', 'running', 'rate', 'randomness', 'length', 'gateThreshold', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it plays`);
  }
  for (const entry of TURING_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('drift').preset.fields, { 'Turing.demo': 'drift' });
});

test('a preset file keeps only the words and switches the machine knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Turing.demo': 'chaos' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Turing.demo': 'seed', 'Turing.gateRing': 'yes' }).fields, { 'Turing.demo': 'seed' });
  assert.equal(read({ 'Turing.randomness': 1 }), null, 'its chance is not a preset\'s to set');
  assert.equal(read({ 'Turing.steps': [] }), null, 'nor its register');
});

test('refused with the reason: a clock that runs, a loop that may change, the gate shown', () => {
  const refuses = (slug, fields) => turingRefuses(byId(slug).preset, turing(fields));
  for (const slug of ['head-glow', 'step-flash', 'trail', 'value-thrown', 'loop-seam', 'gate-flash', 'gate-ring']) {
    assert.match(refuses(slug, { running: false }), /set it Running/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['change-flash', 'ghost']) {
    assert.match(refuses(slug, { randomness: 0 }), /locked/, slug);
    assert.equal(refuses(slug, { randomness: 0, demo: 'drift' }), '', `${slug}: the Drift demo changes its own`);
    assert.equal(refuses(slug), '', `${slug}: the default evolves`);
  }
  for (const slug of ['gate-flash', 'gate-ring']) assert.match(refuses(slug, { showGate: false }), /show the Gate/, slug);
  for (const slug of ['lock', 'threshold', 'seed', 'drift', 'pulse']) {
    assert.equal(refuses(slug, { running: false, randomness: 0, showGate: false }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('head-glow').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a machine wearing its preset, set up to show it', () => {
  assert.deepEqual(TURING_PANELS.map(([id]) => id), ['turing-attention', 'turing-step', 'turing-chance', 'turing-gate', 'turing-demo']);
  const sets = TURING_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of TURING_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('turing-'.length);
    for (const entry of TURING_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const t = control._children.Turing;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(t[path.slice('Turing.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(turingRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(t.running, true, `${entry.slug}: its clock runs`);
      if (group === 'attention') assert.equal(t.demo, 'off', `${entry.slug}: its own register`);
      worn += 1;
    }
  }
  assert.equal(worn, 18);
  for (const [id, make] of TURING_PANELS) {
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

test('every caption on a Turing machine panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of TURING_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 18 * 3, `${captions} captions`);
});
