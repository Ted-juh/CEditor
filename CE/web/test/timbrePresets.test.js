// The Timbre's presets and showcase panels (utils/timbrePresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Timbre): the catalogue, what a file of one keeps, the refusals,
// and the five panels, each tile a pad wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { TIMBRE_PRESETS, TIMBRE_PRESET_GROUPS } from '../src/CE_Application/utils/timbrePresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, timbreRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { TIMBRE_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { timbreMotionOf, timbreMoves } from '../src/CE_Application/utils/timbreMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => TIMBRE_PRESETS.find((e) => e.slug === slug);
const pad = (fields = {}) => {
  const control = createControl('Timbre');
  Object.assign(control._children.Timbre, fields);
  return control;
};

test('the catalogue: five groups in order, 16 presets under Timbre, each surviving its own file, after the Constellation', () => {
  assert.deepEqual(TIMBRE_PRESET_GROUPS.map((g) => g.id), ['attention', 'puck', 'anchors', 'output', 'demo']);
  assert.equal(TIMBRE_PRESETS.length, 16);
  for (const entry of TIMBRE_PRESETS) {
    assert.equal(entry.id, `ce:timbre:${entry.slug}`);
    assert.equal(entry.preset.category, 'Timbre');
    assert.equal(entry.type, 'Timbre');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Timbre');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Constellation', 'after the Constellation');
});

test('all but Attention are one setting of the Timbre section, none of it the pad or its blend', () => {
  for (const entry of TIMBRE_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Timbre.'.length), v]));
    assert.ok(timbreMoves(timbreMotionOf(fields)), entry.slug);
    assert.ok(!['anchors', 'targets', 'power', 'editable', 'x', 'y', 'showAnchors', 'showField'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it sends`);
  }
  for (const entry of TIMBRE_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('visit').preset.fields, { 'Timbre.demo': 'visit' });
});

test('a preset file keeps only the words and switches the pad knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Timbre.demo': 'drift' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Timbre.demo': 'wander', 'Timbre.puckTint': 'yes' }).fields, { 'Timbre.demo': 'wander' });
  assert.equal(read({ 'Timbre.power': 4 }), null, 'how it blends is not a preset\'s to set');
});

test('refused with the reason: something to move the puck, anchors shown, a target, two anchors', () => {
  const refuses = (slug, fields) => timbreRefuses(byId(slug).preset, pad(fields));
  for (const slug of ['trail', 'ripple', 'name-thrown']) {
    assert.match(refuses(slug, { editable: false }), /make it Editable, or give it a Demo/, slug);
    assert.equal(refuses(slug, { editable: false, demo: 'wander' }), '', `${slug}: its Demo moves the puck`);
    assert.equal(refuses(slug), '', `${slug}: a hand moves it`);
  }
  for (const slug of ['weights', 'swell', 'name-thrown']) {
    assert.match(refuses(slug, { showAnchors: false }), /show the Anchors/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  assert.match(refuses('target-bars', { targets: [] }), /add a Target/);
  assert.match(refuses('blend-ring', { anchors: [{ id: 'a', x: 0.5, y: 0.5, values: {} }] }), /fewer than two/);
  for (const slug of ['tint', 'crosshair', 'wander', 'visit', 'pulse']) {
    assert.equal(refuses(slug, { editable: false, showAnchors: false }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('tint').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a pad wearing its preset, its puck moved by a Demo from a place of its own', () => {
  assert.deepEqual(TIMBRE_PANELS.map(([id]) => id), ['timbre-attention', 'timbre-puck', 'timbre-anchors', 'timbre-output', 'timbre-demo']);
  const sets = TIMBRE_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of TIMBRE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('timbre-'.length);
    const places = new Set();
    for (const entry of TIMBRE_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const t = control._children.Timbre;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(t[path.slice('Timbre.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(timbreRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      if (group === 'attention') assert.equal(t.demo, 'off');
      else if (group !== 'demo') assert.equal(t.demo, 'wander', `${entry.slug}: a Demo moves its puck`);
      places.add(`${t.x},${t.y}`);
      worn += 1;
    }
    assert.equal(places.size, TIMBRE_PRESETS.filter((e) => e.group === group).length, `${id}: no two pucks start alike`);
  }
  assert.equal(worn, 16);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Timbre panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of TIMBRE_PANELS) {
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
