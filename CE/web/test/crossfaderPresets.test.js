// The Crossfader's presets and showcase panels (utils/crossfaderPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Crossfader): the catalogue, what a file of one keeps, the
// refusals, and the five panels, each tile a fader wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { CROSSFADER_PRESETS, CROSSFADER_PRESET_GROUPS } from '../src/CE_Application/utils/crossfaderPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, crossfaderRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { CROSSFADER_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { crossfaderMotionOf, crossfaderMoves } from '../src/CE_Application/utils/crossfaderMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => CROSSFADER_PRESETS.find((e) => e.slug === slug);
const fader = (fields = {}) => {
  const control = createControl('Crossfader');
  Object.assign(control._children.Crossfader, fields);
  return control;
};

test('the catalogue: five groups in order, 19 presets under Crossfader, each surviving its own file, after the Drum Pads', () => {
  assert.deepEqual(CROSSFADER_PRESET_GROUPS.map((g) => g.id), ['attention', 'handle', 'blend', 'words', 'demo']);
  assert.equal(CROSSFADER_PRESETS.length, 19);
  for (const entry of CROSSFADER_PRESETS) {
    assert.equal(entry.id, `ce:crossfader:${entry.slug}`);
    assert.equal(entry.preset.category, 'Crossfader');
    assert.equal(entry.type, 'Crossfader');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Crossfader');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Drum Pads', 'after the Drum Pads');
  assert.equal(COMPONENT_PRESETS[at].groups.reduce((n, g) => n + g.entries.length, 0), 19);
});

test('all but Attention are one setting of the Crossfader section, each showing something more', () => {
  for (const entry of CROSSFADER_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^Crossfader\./, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Crossfader.'.length), v]));
    assert.ok(crossfaderMoves(crossfaderMotionOf(fields)) || fields.showGains === true, entry.slug);
    assert.ok(!['mix', 'law', 'detent', 'returnMode', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it is`);
  }
  for (const entry of CROSSFADER_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('gain-meters').preset.fields, { 'Crossfader.showGains': true });
  assert.deepEqual(byId('decibels').preset.fields, { 'Crossfader.readout': 'decibels' });
});

test('a preset file keeps only the words and switches the fader knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Crossfader.demo': 'scratch' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Crossfader.readout': 'percent', 'Crossfader.lift': 1 }).fields, { 'Crossfader.readout': 'percent' });
  assert.equal(read({ 'Crossfader.mix': 0.2 }), null, 'where it is is not a preset\'s to set');
  assert.equal(read({ 'Crossfader.law': 'linear' }), null, 'nor its curve, which is what it sends');
  assert.equal(read({ 'Crossfader.returnMode': 'center' }), null, 'nor its spring');
});

test('refused with the reason: a detent for the snap, a spring for the settle, a hand for what plays under it', () => {
  const refuses = (slug, fields) => crossfaderRefuses(byId(slug).preset, fader(fields));
  assert.equal(refuses('detent-snap'), '', 'a fader has a detent by default');
  assert.match(refuses('detent-snap', { detent: 0 }), /has none/);
  assert.match(refuses('settle'), /stays where it is left/);
  assert.equal(refuses('settle', { returnMode: 'center' }), '');
  assert.match(refuses('settle', { returnMode: 'center', editable: false }), /no hand/);
  assert.match(refuses('lift', { editable: false }), /no hand/);
  for (const slug of ['scratch-trail', 'side-glow', 'gain-meters', 'blend-wash', 'cut-flash', 'percent', 'decibels', 'side-thrown', 'sweep', 'pulse']) {
    assert.equal(refuses(slug, { editable: false }), '', `${slug}: a script or the synth moves it too`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('cut-flash').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a fader wearing its preset, set up to show it', () => {
  assert.deepEqual(CROSSFADER_PANELS.map(([id]) => id), ['crossfader-attention', 'crossfader-handle', 'crossfader-blend', 'crossfader-words', 'crossfader-demo']);
  const sets = CROSSFADER_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, `each its own set among the crossfaders: ${sets.join(', ')}`);
  let worn = 0;
  for (const [id, make] of CROSSFADER_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('crossfader-'.length);
    for (const entry of CROSSFADER_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(control._children.Crossfader[path.slice('Crossfader.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(crossfaderRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.deepEqual(control._children.DeviceBindings?.bindings ?? [], [], `${entry.slug} sends nothing`);
      const demo = control._children.Crossfader.demo;
      if (group === 'attention' || ['lift', 'settle'].includes(entry.slug)) assert.equal(demo, 'off', `${entry.slug} waits for a hand`);
      else assert.notEqual(demo, 'off', `${entry.slug} moves by itself`);
      worn += 1;
    }
  }
  assert.equal(worn, 19);
  for (const [id, make] of CROSSFADER_PANELS) {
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

test('every caption on a crossfader panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of CROSSFADER_PANELS) {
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
