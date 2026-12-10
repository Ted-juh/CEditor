// The Phrase's presets and showcase panels (utils/phrasePresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Phrase): the catalogue, what a file of one keeps, the refusals,
// and the four panels, each tile a phrase wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { PHRASE_PRESETS, PHRASE_PRESET_GROUPS } from '../src/CE_Application/utils/phrasePresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, phraseRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { PHRASE_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { phraseMotionOf, phraseMoves } from '../src/CE_Application/utils/phraseMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => PHRASE_PRESETS.find((e) => e.slug === slug);
const phrase = (fields = {}) => {
  const control = createControl('Phrase');
  Object.assign(control._children.Phrase, fields);
  return control;
};

test('the catalogue: four groups in order, 15 presets under Phrase, each surviving its own file, after the Router', () => {
  assert.deepEqual(PHRASE_PRESET_GROUPS.map((g) => g.id), ['attention', 'play', 'shape', 'demo']);
  assert.equal(PHRASE_PRESETS.length, 15);
  for (const entry of PHRASE_PRESETS) {
    assert.equal(entry.id, `ce:phrase:${entry.slug}`);
    assert.equal(entry.preset.category, 'Phrase');
    assert.equal(entry.type, 'Phrase');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Phrase');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Router', 'after the Router');
});

test('all but Attention are one setting of the Phrase section, none of it the pattern, the key or the clock', () => {
  for (const entry of PHRASE_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Phrase.'.length), v]));
    assert.ok(phraseMoves(phraseMotionOf(fields)), entry.slug);
    assert.ok(!['pattern', 'key', 'scale', 'running', 'rate', 'steps', 'rows', 'direction', 'channel'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it plays`);
  }
  for (const entry of PHRASE_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('transpose').preset.fields, { 'Phrase.demo': 'transpose' });
});

test('a preset file keeps only the words and switches the phrase knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Phrase.demo': 'improvise' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Phrase.demo': 'compose', 'Phrase.contour': 'yes' }).fields, { 'Phrase.demo': 'compose' });
  assert.equal(read({ 'Phrase.scale': 'major' }), null, 'what it plays is not a preset\'s to set');
});

test('refused with the reason: a head stepping, the gutter shown, more than one bar, two notes to join', () => {
  const refuses = (slug, fields) => phraseRefuses(byId(slug).preset, phrase(fields));
  for (const slug of ['column-glow', 'note-flash', 'trail', 'note-thrown', 'row-light', 'bar-flash']) {
    assert.match(refuses(slug, { running: false }), /set it Running, or give it a Demo/, slug);
    assert.equal(refuses(slug, { running: false, demo: 'transpose' }), '', `${slug}: its Demo walks a head`);
    assert.equal(refuses(slug), '', slug);
  }
  assert.match(refuses('row-light', { showGutter: false }), /show the Gutter/);
  assert.match(refuses('bar-flash', { steps: 4, accentEvery: 4 }), /one bar long/);
  assert.match(refuses('contour', { pattern: { '0:0': {} } }), /fewer than two/);
  assert.equal(refuses('contour', { pattern: {}, demo: 'compose' }), '', 'its Demo paints its own');
  for (const slug of ['velocity', 'compose', 'transpose', 'pulse']) {
    assert.equal(refuses(slug, { running: false, showGutter: false, pattern: {} }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('contour').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, each tile a phrase wearing its preset, running at its own pace, the Demo\'s stopped', () => {
  assert.deepEqual(PHRASE_PANELS.map(([id]) => id), ['phrase-attention', 'phrase-play', 'phrase-shape', 'phrase-demo']);
  const sets = PHRASE_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of PHRASE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('phrase-'.length);
    const paces = new Set();
    for (const entry of PHRASE_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const p = control._children.Phrase;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(p[path.slice('Phrase.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(phraseRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      if (group === 'demo') assert.equal(p.running, false, `${entry.slug}: stopped, so nothing is played`);
      else { assert.equal(p.running, true, `${entry.slug}: it runs`); assert.equal(p.demo, 'off'); }
      paces.add(p.rate);
      worn += 1;
    }
    assert.equal(paces.size, PHRASE_PRESETS.filter((e) => e.group === group).length, `${id}: no two at one pace`);
  }
  assert.equal(worn, 15);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Phrase panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of PHRASE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 15 * 3, `${captions} captions`);
});
