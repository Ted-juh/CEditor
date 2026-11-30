// The Looper's presets and showcase panels (utils/orbitPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Looper): the catalogue, what a file of one keeps, the refusals,
// and the five panels, each tile a looper wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { ORBIT_PRESETS, ORBIT_PRESET_GROUPS } from '../src/CE_Application/utils/orbitPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, orbitRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { ORBIT_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { orbitMotionOf, orbitMoves } from '../src/CE_Application/utils/orbitMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => ORBIT_PRESETS.find((e) => e.slug === slug);
const orbit = (fields = {}) => {
  const control = createControl('Orbit');
  Object.assign(control._children.Orbit, fields);
  return control;
};

test('the catalogue: five groups in order, 17 presets under Orbit, each surviving its own file, after the Recorder', () => {
  assert.deepEqual(ORBIT_PRESET_GROUPS.map((g) => g.id), ['attention', 'paths', 'output', 'links', 'demo']);
  assert.equal(ORBIT_PRESETS.length, 17);
  for (const entry of ORBIT_PRESETS) {
    assert.equal(entry.id, `ce:orbit:${entry.slug}`);
    assert.equal(entry.preset.category, 'Orbit');
    assert.equal(entry.type, 'Orbit');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Orbit');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Recorder', 'after the Recorder');
});

test('all but Attention are one setting of the Orbit section, none of it a satellite or the clock', () => {
  for (const entry of ORBIT_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Orbit.'.length), v]));
    assert.ok(orbitMoves(orbitMotionOf(fields)), entry.slug);
    assert.ok(!['nodes', 'running', 'rate', 'phase', 'editable', 'showRings'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it sends`);
  }
  for (const entry of ORBIT_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('speed').preset.fields, { 'Orbit.demo': 'speed' });
});

test('a preset file keeps only the words and switches the orbit knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Orbit.demo': 'spin' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Orbit.demo': 'drag', 'Orbit.links': 'yes' }).fields, { 'Orbit.demo': 'drag' });
  assert.equal(read({ 'Orbit.rate': 1 }), null, 'its speed is not a preset\'s to set');
  assert.equal(read({ 'Orbit.nodes': [] }), null, 'nor its satellites');
});

test('refused with the reason: going round, the rings shown, two satellites', () => {
  const refuses = (slug, fields) => orbitRefuses(byId(slug).preset, orbit(fields));
  for (const slug of ['path-arc', 'lap-flash', 'hub-pulse', 'edge-ticks', 'peak-spark', 'scope', 'line-up']) {
    assert.match(refuses(slug, { running: false }), /set it Running/, slug);
    assert.equal(refuses(slug, { running: false, demo: 'speed' }), '', `${slug}: its Demo turns it`);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['path-arc', 'lap-flash']) assert.match(refuses(slug, { showRings: false }), /show the Rings/, slug);
  for (const slug of ['links', 'line-up']) {
    assert.match(refuses(slug, { nodes: [{ id: 'a' }] }), /fewer than two/, slug);
    assert.match(refuses(slug, { nodes: [{ id: 'a' }, { id: 'b', enabled: false }] }), /fewer than two/, `${slug}: one enabled`);
  }
  for (const slug of ['meters', 'shadow', 'drag', 'speed', 'pulse']) {
    assert.equal(refuses(slug, { running: false, showRings: false }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('meters').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile an orbit wearing its preset, running', () => {
  assert.deepEqual(ORBIT_PANELS.map(([id]) => id), ['orbit-attention', 'orbit-paths', 'orbit-output', 'orbit-links', 'orbit-demo']);
  const sets = ORBIT_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of ORBIT_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('orbit-'.length);
    for (const entry of ORBIT_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const o = control._children.Orbit;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(o[path.slice('Orbit.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(orbitRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(o.running, true, `${entry.slug}: it runs`);
      if (group !== 'demo') assert.equal(o.demo, 'off');
      worn += 1;
    }
  }
  assert.equal(worn, 17);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Orbit panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of ORBIT_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 17 * 3, `${captions} captions`);
});
