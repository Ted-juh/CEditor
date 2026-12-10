// The Panic's presets and showcase panels (utils/panicPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Panic): the catalogue, what a file of one keeps, that nothing is
// refused, and the four panels, each tile a button wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { PANIC_PRESETS, PANIC_PRESET_GROUPS } from '../src/CE_Application/utils/panicPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { PANIC_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { panicMotionOf, panicMoves } from '../src/CE_Application/utils/panicMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => PANIC_PRESETS.find((e) => e.slug === slug);

test('the catalogue: four groups in order, 12 presets under Panic, each surviving its own file, after the Numpad', () => {
  assert.deepEqual(PANIC_PRESET_GROUPS.map((g) => g.id), ['attention', 'alarm', 'fire', 'demo']);
  assert.equal(PANIC_PRESETS.length, 12);
  for (const entry of PANIC_PRESETS) {
    assert.equal(entry.id, `ce:panic:${entry.slug}`);
    assert.equal(entry.preset.category, 'Panic');
    assert.equal(entry.type, 'Panic');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Panic');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Numpad', 'after the Numpad');
});

test('all but Attention are one setting of the Panic section, none of it what it sends', () => {
  for (const entry of PANIC_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Panic.'.length), v]));
    assert.ok(panicMoves(panicMotionOf(fields)), entry.slug);
    assert.ok(!['scope', 'channel', 'resetControllers', 'centreBend', 'clearLocal', 'label', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it sends`);
  }
  for (const entry of PANIC_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('drill').preset.fields, { 'Panic.demo': 'drill' });
});

test('a preset file keeps only the words and switches the button knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Panic.demo': 'storm' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Panic.demo': 'drill', 'Panic.hazard': 'yes' }).fields, { 'Panic.demo': 'drill' });
  assert.equal(read({ 'Panic.scope': 'channel' }), null, 'what it silences is not a preset\'s to set');
});

test('nothing refused: every Panic button fires on Esc, editable or not', () => {
  const pad = createControl('Panic');
  Object.assign(pad._children.Panic, { editable: false, scope: 'channel', showSummary: false });
  for (const entry of PANIC_PRESETS) {
    const applied = applyPresetPatch(pad, entry.preset, { drawn: pad });
    assert.ok(applied.patch && !applied.reason, `${entry.slug}: ${applied.reason}`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('hazard').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, each tile a button wearing its preset; the Fire tiles drilled; Scope ticks the drums only', () => {
  assert.deepEqual(PANIC_PANELS.map(([id]) => id), ['panic-attention', 'panic-alarm', 'panic-fire', 'panic-demo']);
  const sets = PANIC_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of PANIC_PANELS) {
    const panel = make();
    const group = id.slice('panic-'.length);
    for (const entry of PANIC_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const p = control._children.Panic;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(p[path.slice('Panic.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      if (group === 'fire') assert.equal(p.demo, 'drill', `${entry.slug}: drilled`);
      else if (group !== 'demo') assert.equal(p.demo, 'off');
      if (entry.slug === 'scope-ticks') assert.deepEqual([p.scope, p.channel], ['channel', 10]);
      worn += 1;
    }
  }
  assert.equal(worn, 12);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Panic panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of PANIC_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 12 * 3, `${captions} captions`);
});
