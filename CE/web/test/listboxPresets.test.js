// The Listbox's presets and showcase panels (utils/listboxPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Listbox): the catalogue, what a file of one keeps, the refusals
// (hover on a list that highlights no row; the Icon reveal on rows with none; one pick moved on a list that
// picks several), and the five panels, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { LISTBOX_PRESETS, LISTBOX_PRESET_GROUPS } from '../src/CE_Application/utils/listboxPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, listboxRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { LISTBOX_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => LISTBOX_PRESETS.find((e) => e.slug === slug);
const listbox = (cfg = {}, icons = false) => {
  const control = createControl('Listbox');
  Object.assign(control._children.Listbox, cfg);
  if (icons) control._children.Value.rows = control._children.Value.rows.map((row) => ({ ...row, icon: '♪' }));
  return control;
};

test('the catalogue: five groups in order, 17 presets under Listbox, each surviving its own file, after the Combobox', () => {
  assert.deepEqual(LISTBOX_PRESET_GROUPS.map((g) => g.id), ['attention', 'hover', 'select', 'rows', 'demo']);
  assert.equal(LISTBOX_PRESETS.length, 17);
  for (const entry of LISTBOX_PRESETS) {
    assert.equal(entry.id, `ce:listbox:${entry.slug}`);
    assert.equal(entry.preset.category, 'Listbox');
    assert.equal(entry.type, 'Listbox');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Listbox');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Combobox', 'after the Combobox');
});

test('all but Attention are settings of the Listbox section: its own older ones, and the showcase\'s', () => {
  for (const entry of LISTBOX_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.ok(Object.keys(entry.preset.fields).length === 1 && Object.keys(entry.preset.fields)[0].startsWith('Listbox.'), entry.slug);
  }
  assert.deepEqual(['glow', 'slide', 'scale', 'icon'].map((slug) => byId(slug).preset.fields['Listbox.hoverAnim']), ['glow', 'slide', 'scale', 'icon']);
  assert.deepEqual(byId('glide').preset.fields, { 'Listbox.selectionAnim': true });
  assert.deepEqual(byId('smooth-scroll').preset.fields, { 'Listbox.scrollMode': 'smooth' });
});

test('a preset file keeps the listbox\'s own words and switches', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Listbox.hoverAnim': 'glow', 'Listbox.demo': 'browse', 'Listbox.cascade': true, 'Listbox.hoverAnim2': 'x', 'Listbox.scrollMode': 'warp' }).fields,
    { 'Listbox.hoverAnim': 'glow', 'Listbox.demo': 'browse', 'Listbox.cascade': true });
});

test('refused with the reason: hover with no hover highlight; the Icon reveal on rows without icons; one pick on a list that picks several', () => {
  assert.match(listboxRefuses(byId('glow').preset, listbox({ hoverHighlight: false })), /turn Hover on/);
  assert.equal(listboxRefuses(byId('glow').preset, listbox()), '');
  assert.match(listboxRefuses(byId('icon').preset, listbox()), /these rows have none: give the rows Icons/);
  assert.equal(listboxRefuses(byId('icon').preset, listbox({}, true)), '');
  for (const slug of ['browse', 'jump', 'glide']) {
    assert.match(listboxRefuses(byId(slug).preset, listbox({ multiSelect: true })), /picks several: turn Multi-select off/, slug);
    assert.equal(listboxRefuses(byId(slug).preset, listbox()), '', slug);
  }
  assert.equal(listboxRefuses(byId('pick-flash').preset, listbox({ multiSelect: true })), '', 'a flash on each pick');
  assert.equal(applyPresetPatch(createControl('Knob'), byId('cascade').preset).patch, null, 'nor on a knob');
  assert.equal(applyPresetPatch(createControl('Combobox'), byId('cascade').preset).patch, null, 'nor on a combobox');
});

test('the showcase: five panels in five sets, browsed by a Demo where something plays under the pointer or on a pick', () => {
  assert.deepEqual(LISTBOX_PANELS.map(([id]) => id), ['listbox-attention', 'listbox-hover', 'listbox-select', 'listbox-rows', 'listbox-demo']);
  const sets = LISTBOX_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of LISTBOX_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('listbox-'.length);
    for (const entry of LISTBOX_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const lb = control._children.Listbox;
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(lb[path.slice('Listbox.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(listboxRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(control._children.Value.rows.length, 10, 'more than it shows');
      const browsed = group === 'hover' || group === 'select' || group === 'demo';
      assert.equal(lb.demo !== 'off', browsed, `${entry.slug}: ${lb.demo}`);
      worn += 1;
    }
  }
  assert.equal(worn, 17);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Listbox panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of LISTBOX_PANELS) {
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
