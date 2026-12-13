// The Label's presets and showcase panels (utils/labelPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Label): the catalogue, what a file of one keeps, the refusals
// (what is drawn along the words, on words that follow a curve; a Demo, on a label showing a control's
// words), and the five panels, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { LABEL_PRESETS, LABEL_PRESET_GROUPS } from '../src/CE_Application/utils/labelPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, labelRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { LABEL_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { labelMotionOf, labelMoves } from '../src/CE_Application/utils/labelMotion.js';
import { TEXT_EFFECT_NAMES } from '../src/CE_Application/utils/textEffects.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => LABEL_PRESETS.find((e) => e.slug === slug);
const label = (text = {}, position = {}) => {
  const control = createControl('Label');
  Object.assign(control._children.Text, text);
  control._children.Text._children.Position = { ...(control._children.Text._children.Position ?? {}), ...position };
  return control;
};

test('the catalogue: five groups in order, 21 presets under Label, each surviving its own file, after the Touch strip', () => {
  assert.deepEqual(LABEL_PRESET_GROUPS.map((g) => g.id), ['attention', 'arrive', 'change', 'ink', 'demo']);
  assert.equal(LABEL_PRESETS.length, 21);
  for (const entry of LABEL_PRESETS) {
    assert.equal(entry.id, `ce:label:${entry.slug}`);
    assert.equal(entry.preset.category, 'Label');
    assert.equal(entry.type, 'Label');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Label');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Touch strip', 'after the Touch strip');
});

test('Arrive and Change are the text engine\'s own effects on the label\'s words: as the panel opens, and as the words change', () => {
  for (const entry of LABEL_PRESETS.filter((e) => ['arrive', 'change'].includes(e.group))) {
    assert.deepEqual(entry.preset.fields ?? {}, {}, entry.slug);
    const nodes = Object.values(entry.preset.animations);
    assert.ok(nodes.length, entry.slug);
    for (const node of nodes) {
      assert.equal(node.kind, 'text', entry.slug);
      assert.ok(TEXT_EFFECT_NAMES.includes(node.effect), `${entry.slug}: ${node.effect}`);
      assert.deepEqual(node.targets, [{ path: 'Text' }], entry.slug);
      assert.equal(node.trigger.type, entry.group === 'arrive' ? 'always' : 'textChange', entry.slug);
    }
  }
  // A swap's old words leave with the same effect as the new ones arrive, but Decode, whose old words just go.
  for (const slug of ['roll', 'push', 'crossfade']) {
    const ways = Object.values(byId(slug).preset.animations).map((node) => `${node.effect}:${node.way}`).sort();
    assert.deepEqual(ways, [`${byId(slug).preset.animations.wordsIn.effect}:in`, `${byId(slug).preset.animations.wordsIn.effect}:out`], slug);
  }
  assert.equal(byId('shimmer').preset.animations.shimmer.iterations, 'infinite');
});

test('Ink and Demo are settings of the Label section, the Marquee turning the words\' wrapping off', () => {
  for (const entry of LABEL_PRESETS.filter((e) => ['ink', 'demo'].includes(e.group))) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    const own = Object.fromEntries(Object.entries(entry.preset.fields).filter(([k]) => k.startsWith('Label.')).map(([k, v]) => [k.slice('Label.'.length), v]));
    assert.ok(labelMoves(labelMotionOf(own)), entry.slug);
  }
  assert.deepEqual(byId('marquee').preset.fields, { 'Label.marquee': true, 'Text.Multiline.wrapMode': 'none' });
  assert.deepEqual(byId('type').preset.fields, { 'Label.demo': 'type', 'Label.caret': true }, 'typed with a caret');
});

test('a preset file keeps the label\'s own words and switches, and no other wrapping than none', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Label.demo': 'words', 'Label.marker': true, 'Label.caret': 'yes', 'Label.demo2': 'x' }).fields, { 'Label.demo': 'words', 'Label.marker': true });
  assert.deepEqual(read({ 'Text.Multiline.wrapMode': 'word', 'Label.marquee': true }).fields, { 'Label.marquee': true });
});

test('refused with the reason: what is drawn along the words, on words that follow a curve; a Demo, on a label showing a control\'s words', () => {
  for (const slug of ['underline', 'marker', 'caret', 'marquee']) {
    assert.match(labelRefuses(byId(slug).preset, label({}, { flowMode: 'arc' })), /follow a curve: set the Flow to Rotate/, slug);
    assert.equal(labelRefuses(byId(slug).preset, label()), '', slug);
  }
  for (const slug of ['words', 'type']) {
    assert.match(labelRefuses(byId(slug).preset, label({ shows: 'value' })), /shows a control's: clear what it Shows/, slug);
    assert.equal(labelRefuses(byId(slug).preset, label()), '', slug);
  }
  assert.equal(labelRefuses(byId('roll').preset, label({ shows: 'nameValue' })), '', 'a swap plays on the words it shows');
  assert.equal(applyPresetPatch(createControl('Knob'), byId('marker').preset).patch, null, 'nor on a knob');
  const { patch } = applyPresetPatch(label(), byId('marquee').preset);
  assert.equal(patch['Text.Multiline.wrapMode'], 'none');
});

test('the showcase: five panels in five sets, the words changed by a Demo where something plays as they change', () => {
  assert.deepEqual(LABEL_PANELS.map(([id]) => id), ['label-attention', 'label-arrive', 'label-change', 'label-ink', 'label-demo']);
  const sets = LABEL_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of LABEL_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('label-'.length);
    for (const entry of LABEL_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const lb = control._children.Label;
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) {
        const [section, ...rest] = path.split('.');
        const at = section === 'Label' ? lb[rest[0]] : control._children.Text._children.Multiline[rest[1]];
        assert.deepEqual(at, value, `${entry.slug}: ${path}`);
      }
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(labelRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      const changes = group === 'change' || group === 'demo' || ['underline', 'marker', 'caret'].includes(entry.slug);
      assert.equal(lb.demo !== 'off', changes, `${entry.slug}: ${lb.demo}`);
      assert.ok(String(control._children.Text.content).length > 0, entry.slug);
      worn += 1;
    }
  }
  assert.equal(worn, 21);
  const marquee = LABEL_PANELS[3][1]().controls.find((c) => c._children.Core.name === 'Marquee');
  assert.ok(marquee._children.Text.content.length * 20 * 0.5 > marquee._children.Transform.width, 'its words are too long for it');
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption and every tile\'s words on a Label panel read at 4.5:1 on the panel as its set finishes it', () => {
  let words = 0;
  for (const [id, make] of LABEL_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const lb of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(lb._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${lb._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      words += 1;
    }
  }
  assert.ok(words >= 21 * 4, `${words} labels`);
});
