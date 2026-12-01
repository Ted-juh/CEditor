// The Text input's presets and showcase panels (utils/textInputPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Text input): the catalogue, what a file of one keeps, the refusals
// (what plays as a hand types, on a field no hand can type in; the floated name, on a field with none), and
// the four panels, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { TEXT_INPUT_PRESETS, TEXT_INPUT_PRESET_GROUPS } from '../src/CE_Application/utils/textInputPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, textInputRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { TEXT_INPUT_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { textInputMotionOf, textInputMoves } from '../src/CE_Application/utils/textInputMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => TEXT_INPUT_PRESETS.find((e) => e.slug === slug);
const field = (behavior = {}, text = {}, ti = {}) => {
  const control = createControl('TextInput');
  Object.assign(control._children.Behavior, behavior);
  Object.assign(control._children.Text, text);
  Object.assign(control._children.TextInput, ti);
  return control;
};

test('the catalogue: four groups in order, 13 presets under Text input, each surviving its own file, after the Listbox', () => {
  assert.deepEqual(TEXT_INPUT_PRESET_GROUPS.map((g) => g.id), ['attention', 'focus', 'type', 'demo']);
  assert.equal(TEXT_INPUT_PRESETS.length, 13);
  for (const entry of TEXT_INPUT_PRESETS) {
    assert.equal(entry.id, `ce:textinput:${entry.slug}`);
    assert.equal(entry.preset.category, 'Text input');
    assert.equal(entry.type, 'TextInput');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Text input');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Listbox', 'after the Listbox');
});

test('all but Attention are settings of the TextInput section', () => {
  for (const entry of TEXT_INPUT_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    const own = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('TextInput.'.length), v]));
    assert.ok(Object.keys(entry.preset.fields).every((k) => k.startsWith('TextInput.')) && textInputMoves(textInputMotionOf(own)), entry.slug);
  }
});

test('a preset file keeps the text input\'s own words and switches', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'TextInput.demo': 'words', 'TextInput.keyFlash': true, 'TextInput.focusRing': 'yes', 'TextInput.demoWords': 'A' }).fields, { 'TextInput.demo': 'words', 'TextInput.keyFlash': true });
});

test('refused with the reason: what plays as a hand types on a field no hand can type in; the name on a field with none', () => {
  for (const slug of ['focus-ring', 'focus-line', 'key-flash', 'commit-flash']) {
    assert.match(textInputRefuses(byId(slug).preset, field({ keyboardEnabled: false })), /no hand can: let it take the keyboard/, slug);
    assert.equal(textInputRefuses(byId(slug).preset, field({ keyboardEnabled: false }, {}, { demo: 'type' })), '', `${slug}: a Demo types`);
    assert.equal(textInputRefuses(byId(slug).preset, field()), '', slug);
  }
  assert.match(textInputRefuses(byId('float-name').preset, field({}, { content: '' })), /has none: give it a placeholder/);
  assert.equal(textInputRefuses(byId('float-name').preset, field()), '');
  assert.equal(applyPresetPatch(createControl('Knob'), byId('count').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, typed into by a Demo everywhere but Attention', () => {
  assert.deepEqual(TEXT_INPUT_PANELS.map(([id]) => id), ['textinput-attention', 'textinput-focus', 'textinput-type', 'textinput-demo']);
  const sets = TEXT_INPUT_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of TEXT_INPUT_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('textinput-'.length);
    for (const entry of TEXT_INPUT_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const ti = control._children.TextInput;
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(ti[path.slice('TextInput.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(textInputRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(ti.demo !== 'off', group !== 'attention', `${entry.slug}: ${ti.demo}`);
      worn += 1;
    }
  }
  assert.equal(worn, 13);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Text input panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of TEXT_INPUT_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.equal(captions, 13 * 3 + 2 * 4);
});
