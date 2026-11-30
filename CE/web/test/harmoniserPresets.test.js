// The Harmoniser's presets and showcase panels (utils/harmoniserPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Harmoniser): the catalogue, what a file of one keeps, the refusals,
// and the four panels, each tile a harmoniser wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { HARMONISER_PRESETS, HARMONISER_PRESET_GROUPS } from '../src/CE_Application/utils/harmoniserPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, harmoniserRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { HARMONISER_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { harmoniserMotionOf, harmoniserMoves } from '../src/CE_Application/utils/harmoniserMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => HARMONISER_PRESETS.find((e) => e.slug === slug);
const harmoniser = (fields = {}) => {
  const control = createControl('Harmoniser');
  Object.assign(control._children.Harmoniser, fields);
  return control;
};

test('the catalogue: four groups in order, 14 presets under Harmoniser, each surviving its own file, after the Setlist', () => {
  assert.deepEqual(HARMONISER_PRESET_GROUPS.map((g) => g.id), ['attention', 'chord', 'keys', 'demo']);
  assert.equal(HARMONISER_PRESETS.length, 14);
  for (const entry of HARMONISER_PRESETS) {
    assert.equal(entry.id, `ce:harmoniser:${entry.slug}`);
    assert.equal(entry.preset.category, 'Harmoniser');
    assert.equal(entry.type, 'Harmoniser');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Harmoniser');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Setlist', 'after the Setlist');
});

test('all but Attention are one setting of the Harmoniser section, none of it the harmony or what is sent', () => {
  for (const entry of HARMONISER_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Harmoniser.'.length), v]));
    assert.ok(harmoniserMoves(harmoniserMotionOf(fields)), entry.slug);
    assert.ok(!['mode', 'key', 'scale', 'size', 'shape', 'voicing', 'channel', 'keepPlayed', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it plays`);
  }
  for (const entry of HARMONISER_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('scale').preset.fields, { 'Harmoniser.demo': 'scale' });
});

test('a preset file keeps only the words and switches the harmoniser knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Harmoniser.demo': 'arpeggio' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Harmoniser.demo': 'melody', 'Harmoniser.arcs': 'yes' }).fields, { 'Harmoniser.demo': 'melody' });
  assert.equal(read({ 'Harmoniser.voicing': 'open' }), null, 'what it plays is not a preset\'s to set');
});

test('refused with the reason: a harmony that adds notes, for what draws them', () => {
  const refuses = (slug, fields) => harmoniserRefuses(byId(slug).preset, harmoniser(fields));
  for (const slug of ['bloom', 'arcs', 'intervals']) {
    assert.match(refuses(slug, { mode: 'memory', shape: [0] }), /adds none/, slug);
    assert.equal(refuses(slug, { mode: 'memory', shape: [0, 7] }), '', `${slug}: a fifth added`);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['name-thrown', 'glow', 'release', 'note-names', 'melody', 'scale', 'pulse']) {
    assert.equal(refuses(slug, { mode: 'memory', shape: [0], editable: false }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('arcs').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, each tile a harmoniser wearing its preset, played by a Demo in a key of its own', () => {
  assert.deepEqual(HARMONISER_PANELS.map(([id]) => id), ['harmoniser-attention', 'harmoniser-chord', 'harmoniser-keys', 'harmoniser-demo']);
  const sets = HARMONISER_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of HARMONISER_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('harmoniser-'.length);
    const keys = new Set();
    for (const entry of HARMONISER_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const h = control._children.Harmoniser;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(h[path.slice('Harmoniser.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(harmoniserRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      if (group === 'attention') assert.equal(h.demo, 'off');
      else if (group !== 'demo') assert.equal(h.demo, 'melody', `${entry.slug}: a Demo plays it`);
      keys.add(h.key);
      worn += 1;
    }
    assert.equal(keys.size, HARMONISER_PRESETS.filter((e) => e.group === group).length, `${id}: no two in one key`);
  }
  assert.equal(worn, 14);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Harmoniser panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of HARMONISER_PANELS) {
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
