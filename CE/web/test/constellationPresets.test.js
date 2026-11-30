// The Constellation's presets and showcase panels (utils/constellationPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Constellation): the catalogue, what a file of one keeps, the
// refusals, and the five panels, each tile a map wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { CONSTELLATION_PRESETS, CONSTELLATION_PRESET_GROUPS } from '../src/CE_Application/utils/constellationPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, constellationRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { CONSTELLATION_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { constellationMotionOf, constellationMoves } from '../src/CE_Application/utils/constellationMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => CONSTELLATION_PRESETS.find((e) => e.slug === slug);
const map = (fields = {}) => {
  const control = createControl('Constellation');
  Object.assign(control._children.Constellation, fields);
  return control;
};

test('the catalogue: five groups in order, 16 presets under Constellation, each surviving its own file, after the Kinetic', () => {
  assert.deepEqual(CONSTELLATION_PRESET_GROUPS.map((g) => g.id), ['attention', 'probe', 'stars', 'output', 'demo']);
  assert.equal(CONSTELLATION_PRESETS.length, 16);
  for (const entry of CONSTELLATION_PRESETS) {
    assert.equal(entry.id, `ce:constellation:${entry.slug}`);
    assert.equal(entry.preset.category, 'Constellation');
    assert.equal(entry.type, 'Constellation');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Constellation');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Kinetic', 'after the Kinetic');
});

test('all but Attention are one setting of the Constellation section, none of it the map or its blend', () => {
  for (const entry of CONSTELLATION_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Constellation.'.length), v]));
    assert.ok(constellationMoves(constellationMotionOf(fields)), entry.slug);
    assert.ok(!['presets', 'targets', 'mode', 'blendPower', 'running', 'wanderRate', 'editable', 'showLinks', 'probeX', 'probeY'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it sends`);
  }
  for (const entry of CONSTELLATION_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('tour').preset.fields, { 'Constellation.demo': 'tour' });
});

test('a preset file keeps only the words and switches the map knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Constellation.demo': 'orbit' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Constellation.demo': 'drift', 'Constellation.twinkle': 'yes' }).fields, { 'Constellation.demo': 'drift' });
  assert.equal(read({ 'Constellation.mode': 'snap' }), null, 'how it blends is not a preset\'s to set');
});

test('refused with the reason: something to move the probe, a blend to draw, links to run along', () => {
  const refuses = (slug, fields) => constellationRefuses(byId(slug).preset, map(fields));
  for (const slug of ['trail', 'ripple', 'recall-flash', 'name-thrown']) {
    assert.match(refuses(slug, { running: false, editable: false }), /let it wander, or make it Editable/, slug);
    assert.equal(refuses(slug, { running: false, editable: false, demo: 'drift' }), '', `${slug}: its Demo moves the probe`);
    assert.equal(refuses(slug, { running: true, editable: false }), '', `${slug}: it wanders`);
    assert.equal(refuses(slug), '', `${slug}: a hand moves it`);
  }
  for (const slug of ['weights', 'halo']) {
    assert.match(refuses(slug, { mode: 'snap' }), /set it to Morph/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  assert.match(refuses('link-pulse', { showLinks: false }), /show the Links/);
  for (const slug of ['twinkle', 'target-bars', 'drift', 'tour', 'pulse']) {
    assert.equal(refuses(slug, { running: false, editable: false, mode: 'snap', showLinks: false }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('twinkle').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a map wearing its preset, its probe wandering or a Demo moving it', () => {
  assert.deepEqual(CONSTELLATION_PANELS.map(([id]) => id), ['constellation-attention', 'constellation-probe', 'constellation-stars', 'constellation-output', 'constellation-demo']);
  const sets = CONSTELLATION_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of CONSTELLATION_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('constellation-'.length);
    const paces = new Set();
    for (const entry of CONSTELLATION_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const c = control._children.Constellation;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(c[path.slice('Constellation.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(constellationRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      if (group === 'demo') assert.equal(c.running, false, `${entry.slug}: its Demo moves the probe, not the wander`);
      else { assert.equal(c.running, true, `${entry.slug}: it wanders`); assert.equal(c.demo, 'off'); }
      paces.add(c.wanderRate);
      worn += 1;
    }
    if (group !== 'demo') assert.equal(paces.size, CONSTELLATION_PRESETS.filter((e) => e.group === group).length, `${id}: no two wander alike`);
  }
  assert.equal(worn, 16);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Constellation panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of CONSTELLATION_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 16 * 3, `${captions} captions`);
});
