// The Combobox's presets and showcase panels (utils/comboboxPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Combobox): the catalogue, what a file of one keeps, the refusals
// (dots on too many options; a Demo on too few), and the five panels, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { COMBOBOX_PRESETS, COMBOBOX_PRESET_GROUPS } from '../src/CE_Application/utils/comboboxPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, comboboxRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { COMBOBOX_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { comboboxMotionOf, comboboxMoves } from '../src/CE_Application/utils/comboboxMotion.js';
import { TEXT_EFFECT_NAMES } from '../src/CE_Application/utils/textEffects.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => COMBOBOX_PRESETS.find((e) => e.slug === slug);
const combobox = (count) => {
  const control = createControl('Combobox');
  const template = control._children.Value.rows[0];
  control._children.Value.rows = Array.from({ length: count }, (_, k) => ({ ...template, id: `o${k}`, displayText: `O${k}`, internalValue: `o${k}` }));
  return control;
};

test('the catalogue: five groups in order, 17 presets under Combobox, each surviving its own file, after the Label', () => {
  assert.deepEqual(COMBOBOX_PRESET_GROUPS.map((g) => g.id), ['attention', 'choose', 'open', 'place', 'demo']);
  assert.equal(COMBOBOX_PRESETS.length, 17);
  for (const entry of COMBOBOX_PRESETS) {
    assert.equal(entry.id, `ce:combobox:${entry.slug}`);
    assert.equal(entry.preset.category, 'Combobox');
    assert.equal(entry.type, 'Combobox');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Combobox');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Label', 'after the Label');
});

test('Choose is the text engine\'s swaps on the shown option; Open, Place and Demo are settings of the Combobox section', () => {
  for (const entry of COMBOBOX_PRESETS.filter((e) => e.group === 'choose')) {
    for (const node of Object.values(entry.preset.animations)) {
      assert.equal(node.kind, 'text', entry.slug);
      assert.ok(TEXT_EFFECT_NAMES.includes(node.effect), entry.slug);
      assert.deepEqual(node.targets, [{ path: 'Text' }]);
      assert.equal(node.trigger.type, 'textChange');
    }
  }
  for (const entry of COMBOBOX_PRESETS.filter((e) => ['open', 'place', 'demo'].includes(e.group))) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.ok(Object.keys(entry.preset.fields).every((k) => k.startsWith('Combobox.')), entry.slug);
    const own = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Combobox.'.length), v]));
    assert.ok(comboboxMoves(comboboxMotionOf(own)), entry.slug);
  }
});

test('a preset file keeps the combobox\'s own words and switches', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Combobox.demo': 'jump', 'Combobox.optionDots': true, 'Combobox.listDrop': 1, 'Combobox.demo2': 'x' }).fields, { 'Combobox.demo': 'jump', 'Combobox.optionDots': true });
});

test('refused with the reason: the dots on more than twelve options; a Demo on fewer than two', () => {
  assert.match(comboboxRefuses(byId('dots').preset, combobox(13)), /a dot for each option, and this one has 13: use the Count/);
  assert.equal(comboboxRefuses(byId('dots').preset, combobox(12)), '');
  assert.equal(comboboxRefuses(byId('count').preset, combobox(40)), '', 'the count counts any');
  for (const slug of ['step', 'jump']) {
    assert.match(comboboxRefuses(byId(slug).preset, combobox(1)), /fewer than two: add Options/, slug);
    assert.equal(comboboxRefuses(byId(slug).preset, combobox(2)), '', slug);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('glide').preset).patch, null, 'nor on a knob');
  assert.equal(applyPresetPatch(createControl('Listbox'), byId('glide').preset).patch, null, 'nor on a listbox');
});

test('the showcase: five panels in five sets, chosen by a Demo where something plays as the choice changes', () => {
  assert.deepEqual(COMBOBOX_PANELS.map(([id]) => id), ['combobox-attention', 'combobox-choose', 'combobox-open', 'combobox-place', 'combobox-demo']);
  const sets = COMBOBOX_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of COMBOBOX_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('combobox-'.length);
    for (const entry of COMBOBOX_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const cb = control._children.Combobox;
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(cb[path.slice('Combobox.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(comboboxRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.ok(control._children.Value.rows.length >= 4, entry.slug);
      const chosen = group === 'choose' || group === 'demo' || ['pick-flash', 'dots', 'count'].includes(entry.slug);
      assert.equal(cb.demo !== 'off', chosen, `${entry.slug}: ${cb.demo}`);
      worn += 1;
    }
  }
  assert.equal(worn, 17);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Combobox panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of COMBOBOX_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.equal(captions, 17 * 3 + 2 * 5);
});
