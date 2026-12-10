// The Setlist's presets and showcase panels (utils/setlistPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Setlist): the catalogue, what a file of one keeps, the refusals,
// and the four panels, each tile a setlist wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { SETLIST_PRESETS, SETLIST_PRESET_GROUPS } from '../src/CE_Application/utils/setlistPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, setlistRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SETLIST_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { setlistMotionOf, setlistMoves } from '../src/CE_Application/utils/setlistMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => SETLIST_PRESETS.find((e) => e.slug === slug);
const setlist = (fields = {}) => {
  const control = createControl('Setlist');
  Object.assign(control._children.Setlist, fields);
  return control;
};
const withTempo = (bpm) => [{ id: 'a', name: 'A', bpm }, { id: 'b', name: 'B', bpm: null }];

test('the catalogue: four groups in order, 14 presets under Setlist, each surviving its own file, after the Phrase', () => {
  assert.deepEqual(SETLIST_PRESET_GROUPS.map((g) => g.id), ['attention', 'change', 'ahead', 'demo']);
  assert.equal(SETLIST_PRESETS.length, 14);
  for (const entry of SETLIST_PRESETS) {
    assert.equal(entry.id, `ce:setlist:${entry.slug}`);
    assert.equal(entry.preset.category, 'Setlist');
    assert.equal(entry.type, 'Setlist');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Setlist');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Phrase', 'after the Phrase');
});

test('all but Attention are one setting of the Setlist section, none of it the scenes, the pedal or what is sent', () => {
  for (const entry of SETLIST_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Setlist.'.length), v]));
    assert.ok(setlistMoves(setlistMotionOf(fields)), entry.slug);
    assert.ok(!['scenes', 'index', 'wrap', 'channel', 'sendProgram', 'footEnabled', 'footCc', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it recalls`);
  }
  for (const entry of SETLIST_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('jump').preset.fields, { 'Setlist.demo': 'jump' });
});

test('a preset file keeps only the words and switches the setlist knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Setlist.demo': 'shuffle' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Setlist.demo': 'step', 'Setlist.slide': 'yes' }).fields, { 'Setlist.demo': 'step' });
  assert.equal(read({ 'Setlist.wrap': true }), null, 'how the set runs is not a preset\'s to set');
});

test('refused with the reason: two scenes and something to change them, the header, a tempo', () => {
  const refuses = (slug, fields) => setlistRefuses(byId(slug).preset, setlist(fields));
  for (const slug of ['slide', 'flash', 'name-thrown', 'lamp']) {
    assert.match(refuses(slug, { editable: false, footEnabled: false }), /nothing changes this one/, slug);
    assert.equal(refuses(slug, { editable: false, footEnabled: false, demo: 'jump' }), '', `${slug}: its Demo changes it`);
    assert.equal(refuses(slug, { editable: false }), '', `${slug}: the pedal changes it`);
    assert.match(refuses(slug, { scenes: [{ id: 'a', name: 'A' }] }), /this list has one/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  assert.match(refuses('up-next', { scenes: [{ id: 'a', name: 'A' }] }), /this list has one/);
  for (const slug of ['lamp', 'progress']) assert.match(refuses(slug, { showHeader: false }), /show the Header/, slug);
  assert.match(refuses('tempo-pulse'), /no scene here has one/, 'the default scenes have no tempo');
  assert.equal(refuses('tempo-pulse', { scenes: withTempo(120) }), '');
  for (const slug of ['step', 'jump', 'pulse']) assert.equal(refuses(slug, { scenes: [], showHeader: false, editable: false, footEnabled: false }), '', `${slug}: plays as it is`);
  assert.equal(applyPresetPatch(createControl('Knob'), byId('slide').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, each tile a seven-song setlist wearing its preset, stepped by a Demo from a song of its own', () => {
  assert.deepEqual(SETLIST_PANELS.map(([id]) => id), ['setlist-attention', 'setlist-change', 'setlist-ahead', 'setlist-demo']);
  const sets = SETLIST_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of SETLIST_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('setlist-'.length);
    const starts = new Set();
    for (const entry of SETLIST_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const l = control._children.Setlist;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(l[path.slice('Setlist.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(setlistRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(l.scenes.length, 7);
      if (group === 'attention') assert.equal(l.demo, 'off');
      else if (group !== 'demo') assert.equal(l.demo, 'step', `${entry.slug}: a Demo steps it`);
      starts.add(l.index);
      worn += 1;
    }
    assert.equal(starts.size, SETLIST_PRESETS.filter((e) => e.group === group).length, `${id}: no two on one song`);
  }
  assert.equal(worn, 14);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Setlist panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of SETLIST_PANELS) {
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
