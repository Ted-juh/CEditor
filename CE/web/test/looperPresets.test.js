// The Looper's presets and showcase panels (utils/looperPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Looper): the catalogue, what a file of one keeps, the refusals,
// and the five panels, each tile a looper wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { LOOPER_PRESETS, LOOPER_PRESET_GROUPS } from '../src/CE_Application/utils/looperPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, looperRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { LOOPER_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { looperMotionOf, looperMoves } from '../src/CE_Application/utils/looperMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => LOOPER_PRESETS.find((e) => e.slug === slug);
const looper = (fields = {}) => {
  const control = createControl('Looper');
  Object.assign(control._children.Looper, fields);
  return control;
};

test('the catalogue: five groups in order, 18 presets under Looper, each surviving its own file, after the Matrix', () => {
  assert.deepEqual(LOOPER_PRESET_GROUPS.map((g) => g.id), ['attention', 'loop', 'curve', 'record', 'demo']);
  assert.equal(LOOPER_PRESETS.length, 18);
  for (const entry of LOOPER_PRESETS) {
    assert.equal(entry.id, `ce:looper:${entry.slug}`);
    assert.equal(entry.preset.category, 'Looper');
    assert.equal(entry.type, 'Looper');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Looper');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Matrix', 'after the Matrix');
});

test('all but Attention are one setting of the Looper section, none of it a take or the loop', () => {
  for (const entry of LOOPER_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Looper.'.length), v]));
    assert.ok(looperMoves(looperMotionOf(fields)), entry.slug);
    assert.ok(!['lanes', 'running', 'loopSeconds', 'syncToTransport', 'loopBars', 'editable', 'phase'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it plays`);
  }
  for (const entry of LOOPER_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('shapes').preset.fields, { 'Looper.demo': 'shapes' });
});

test('a preset file keeps only the words and switches the looper knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Looper.demo': 'scribble' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Looper.demo': 'draw', 'Looper.readout': 'yes' }).fields, { 'Looper.demo': 'draw' });
  assert.equal(read({ 'Looper.lanes': [] }), null, 'its takes are not a preset\'s to set');
  assert.equal(read({ 'Looper.running': false }), null, 'nor whether its loop runs');
});

test('refused with the reason: a loop that runs, a playhead to follow, a hand that may record', () => {
  const refuses = (slug, fields) => looperRefuses(byId(slug).preset, looper(fields));
  for (const slug of ['lap-flash', 'trail', 'played-lit', 'lap-lamps']) {
    assert.match(refuses(slug, { running: false }), /set it Running/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  assert.match(refuses('trail', { showPlayhead: false }), /show the Playhead/);
  for (const slug of ['rec-glow', 'pen', 'take-swap']) {
    assert.match(refuses(slug, { editable: false }), /make it Editable/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['bead-glow', 'readout', 'peaks', 'level', 'draw', 'shapes', 'pulse']) {
    assert.equal(refuses(slug, { running: false, editable: false, showPlayhead: false }), '', `${slug}: it plays on whatever takes it has`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('lap-flash').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a looper wearing its preset, set up to show it', () => {
  assert.deepEqual(LOOPER_PANELS.map(([id]) => id), ['looper-attention', 'looper-loop', 'looper-curve', 'looper-record', 'looper-demo']);
  const sets = LOOPER_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of LOOPER_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('looper-'.length);
    for (const entry of LOOPER_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const l = control._children.Looper;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(l[path.slice('Looper.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(looperRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(l.running, true, `${entry.slug}: its loop runs`);
      assert.ok(l.lanes.length === 2 && l.lanes.every((lane) => lane.points.length > 10), `${entry.slug}: two takes in it`);
      assert.ok(l.lanes.every((lane) => !lane.binding && !lane.bindings), `${entry.slug}: bound to nothing, so nothing is sent`);
      if (group === 'record') assert.equal(l.demo, 'draw', `${entry.slug}: the Demo's hand records`);
      else if (group !== 'demo') assert.equal(l.demo, 'off', `${entry.slug}: its own takes`);
      worn += 1;
    }
  }
  assert.equal(worn, 18);
  for (const [id, make] of LOOPER_PANELS) {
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

test('every caption on a Looper panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of LOOPER_PANELS) {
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
