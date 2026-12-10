// The Note Ribbon's presets and showcase panels (utils/noteRibbonPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Note Ribbon): the catalogue, what a file of one keeps, the
// refusals, and the five panels, each tile a strip wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { NOTE_RIBBON_PRESETS, NOTE_RIBBON_PRESET_GROUPS } from '../src/CE_Application/utils/noteRibbonPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, noteRibbonRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { NOTE_RIBBON_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { ribbonMotionOf, ribbonMoves } from '../src/CE_Application/utils/noteRibbonMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => NOTE_RIBBON_PRESETS.find((e) => e.slug === slug);
const strip = (fields = {}) => {
  const control = createControl('NoteRibbon');
  Object.assign(control._children.NoteRibbon, fields);
  return control;
};

test('the catalogue: five groups in order, 18 presets under Note Ribbon, each surviving its own file, after the Chord Pad and Arp', () => {
  assert.deepEqual(NOTE_RIBBON_PRESET_GROUPS.map((g) => g.id), ['attention', 'touch', 'notes', 'glide', 'demo']);
  assert.equal(NOTE_RIBBON_PRESETS.length, 18);
  for (const entry of NOTE_RIBBON_PRESETS) {
    assert.equal(entry.id, `ce:noteribbon:${entry.slug}`);
    assert.equal(entry.preset.category, 'Note Ribbon');
    assert.equal(entry.type, 'NoteRibbon');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Note Ribbon');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Chord Pad and Arp', 'after the Chord Pad and Arp');
});

test('all but Attention are one setting of the NoteRibbon section, each showing something more', () => {
  for (const entry of NOTE_RIBBON_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('NoteRibbon.'.length), v]));
    assert.ok(ribbonMoves(ribbonMotionOf(fields)), entry.slug);
    assert.ok(!['mode', 'key', 'scale', 'editable', 'latch'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it plays`);
  }
  for (const entry of NOTE_RIBBON_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
});

test('a preset file keeps only the words and switches the strip knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'NoteRibbon.demo': 'solo' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'NoteRibbon.demo': 'melody', 'NoteRibbon.trail': 1 }).fields, { 'NoteRibbon.demo': 'melody' });
  assert.equal(read({ 'NoteRibbon.mode': 'glide' }), null, 'how it plays is not a preset\'s to set');
  assert.equal(read({ 'NoteRibbon.key': 2 }), null, 'nor its key');
});

test('refused with the reason: the pull wants zones, and what the touch shows wants something to play the strip', () => {
  const refuses = (slug, fields) => noteRibbonRefuses(byId(slug).preset, strip(fields));
  assert.equal(refuses('snap-pull'), '', 'a strip snaps by default');
  assert.equal(refuses('snap-pull', { mode: 'chromatic' }), '');
  assert.match(refuses('snap-pull', { mode: 'glide' }), /glides/);
  for (const slug of ['zone-glow', 'trail', 'ripple', 'lift', 'note-thrown', 'interval', 'afterglow', 'pitch-bubble']) {
    assert.equal(refuses(slug), '', slug);
    assert.match(refuses(slug, { editable: false }), /Nothing plays this strip/, slug);
    assert.equal(refuses(slug, { editable: false, demo: 'melody' }), '', `${slug}: a Demo plays it`);
  }
  assert.equal(refuses('scale-degrees', { editable: false }), '', 'the degrees are drawn whatever plays');
  assert.equal(applyPresetPatch(createControl('Knob'), byId('trail').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a strip wearing its preset, set up to show it', () => {
  assert.deepEqual(NOTE_RIBBON_PANELS.map(([id]) => id), ['noteribbon-attention', 'noteribbon-touch', 'noteribbon-notes', 'noteribbon-glide', 'noteribbon-demo']);
  const sets = NOTE_RIBBON_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of NOTE_RIBBON_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('noteribbon-'.length);
    for (const entry of NOTE_RIBBON_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(control._children.NoteRibbon[path.slice('NoteRibbon.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(noteRibbonRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      const demo = control._children.NoteRibbon.demo;
      if (group === 'attention') assert.equal(demo, 'off', `${entry.slug} stands still`);
      else assert.notEqual(demo, 'off', `${entry.slug} plays by itself`);
      worn += 1;
    }
  }
  assert.equal(worn, 18);
  const glide = NOTE_RIBBON_PANELS.find(([id]) => id === 'noteribbon-glide')[1]().controls;
  assert.equal(glide.find((c) => c._children.Core.name === 'PitchBubble')._children.NoteRibbon.mode, 'glide', 'the bubble shows its cents on a gliding strip');
  for (const [id, make] of NOTE_RIBBON_PANELS) {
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

test('every caption on a Note Ribbon panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of NOTE_RIBBON_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 18 * 3, `${captions} captions`);
});
