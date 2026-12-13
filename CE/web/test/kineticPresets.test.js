// The Kinetic's presets and showcase panels (utils/kineticPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Kinetic): the catalogue, what a file of one keeps, the refusals,
// and the five panels, each tile a box wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { KINETIC_PRESETS, KINETIC_PRESET_GROUPS } from '../src/CE_Application/utils/kineticPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, kineticRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { KINETIC_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { kineticMotionOf, kineticMoves } from '../src/CE_Application/utils/kineticMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => KINETIC_PRESETS.find((e) => e.slug === slug);
const kinetic = (fields = {}) => {
  const control = createControl('Kinetic');
  Object.assign(control._children.Kinetic, fields);
  return control;
};

test('the catalogue: five groups in order, 17 presets under Kinetic, each surviving its own file, after the Orbit', () => {
  assert.deepEqual(KINETIC_PRESET_GROUPS.map((g) => g.id), ['attention', 'ball', 'walls', 'output', 'demo']);
  assert.equal(KINETIC_PRESETS.length, 17);
  for (const entry of KINETIC_PRESETS) {
    assert.equal(entry.id, `ce:kinetic:${entry.slug}`);
    assert.equal(entry.preset.category, 'Kinetic');
    assert.equal(entry.type, 'Kinetic');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Kinetic');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Orbit', 'after the Orbit');
});

test('all but Attention are one setting of the Kinetic section, none of it the physics', () => {
  for (const entry of KINETIC_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Kinetic.'.length), v]));
    assert.ok(kineticMoves(kineticMotionOf(fields)), entry.slug);
    assert.ok(!['gravity', 'restitution', 'friction', 'running', 'initial', 'editable', 'showWalls'].some((key) => key in fields), `${entry.slug} changes how it draws, not how it moves`);
  }
  for (const entry of KINETIC_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('tilt').preset.fields, { 'Kinetic.demo': 'tilt' });
});

test('a preset file keeps only the words and switches the box knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Kinetic.demo': 'throw' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Kinetic.demo': 'fling', 'Kinetic.ghosts': 'yes' }).fields, { 'Kinetic.demo': 'fling' });
  assert.equal(read({ 'Kinetic.gravity': 1 }), null, 'its physics are not a preset\'s to set');
});

test('refused with the reason: a ball flying, the walls shown', () => {
  const refuses = (slug, fields) => kineticRefuses(byId(slug).preset, kinetic(fields));
  for (const slug of ['squash', 'heat', 'ghosts', 'arrow', 'wall-flash', 'impact-ring', 'bounce-count', 'gate-lamp']) {
    assert.match(refuses(slug, { running: false }), /set it Running/, slug);
    assert.equal(refuses(slug, { running: false, demo: 'fling' }), '', `${slug}: its Demo flies a ball`);
    assert.equal(refuses(slug), '', slug);
  }
  assert.match(refuses('wall-flash', { showWalls: false }), /show the Walls/);
  for (const slug of ['crosshair', 'speed-meter', 'fling', 'tilt', 'pulse']) {
    assert.equal(refuses(slug, { running: false, showWalls: false }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('ghosts').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a box wearing its preset, running, launched its own way', () => {
  assert.deepEqual(KINETIC_PANELS.map(([id]) => id), ['kinetic-attention', 'kinetic-ball', 'kinetic-walls', 'kinetic-output', 'kinetic-demo']);
  const sets = KINETIC_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of KINETIC_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('kinetic-'.length);
    const launches = new Set();
    for (const entry of KINETIC_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const k = control._children.Kinetic;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(k[path.slice('Kinetic.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(kineticRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(k.running, true, `${entry.slug}: it runs`);
      launches.add(JSON.stringify(k.initial));
      if (group !== 'demo') assert.equal(k.demo, 'off');
      worn += 1;
    }
    assert.equal(launches.size, KINETIC_PRESETS.filter((e) => e.group === group).length, `${id}: no two launched alike`);
  }
  assert.equal(worn, 17);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Kinetic panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of KINETIC_PANELS) {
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
