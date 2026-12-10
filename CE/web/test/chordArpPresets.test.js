// The Chord Pad's and the Arp's presets and showcase panels (utils/chordArpPresets.js,
// scripts/componentPanels.js; docs/design/component-presets.md, The Chord Pad and Arp): the catalogue,
// what a file of one keeps, the refusals, and the five panels, each tile the control its preset is for,
// nothing on any of them playing for real, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { CHORD_ARP_PRESETS, CHORD_ARP_PRESET_GROUPS } from '../src/CE_Application/utils/chordArpPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, chordArpRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { CHORD_ARP_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { chordMotionOf, chordMoves, arpMotionOf, arpMoves } from '../src/CE_Application/utils/chordArpMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => CHORD_ARP_PRESETS.find((e) => e.slug === slug);
const make = (type, fields = {}) => {
  const control = createControl(type);
  Object.assign(control._children[type], fields);
  return control;
};

test('the catalogue: five groups in order, 18 presets under Chord Pad and Arp, each for its control, after the Crossfader', () => {
  assert.deepEqual(CHORD_ARP_PRESET_GROUPS.map((g) => g.id), ['attention', 'chord', 'walk', 'words', 'demo']);
  assert.equal(CHORD_ARP_PRESETS.length, 18);
  for (const entry of CHORD_ARP_PRESETS) {
    assert.equal(entry.id, `ce:chordarp:${entry.slug}`);
    assert.equal(entry.preset.category, 'Chord Pad and Arp');
    assert.ok(['ChordPad', 'Arp'].includes(entry.type), entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.ok(path.startsWith(`${entry.type}.`), `${entry.slug}: ${path} is its control's`);
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  assert.deepEqual(CHORD_ARP_PRESETS.filter((e) => e.group === 'walk').map((e) => e.type), ['Arp', 'Arp', 'Arp', 'Arp']);
  assert.deepEqual(CHORD_ARP_PRESETS.filter((e) => e.group === 'chord').map((e) => e.type), ['ChordPad', 'ChordPad', 'ChordPad', 'ChordPad']);
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Chord Pad and Arp');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Crossfader', 'after the Crossfader');
});

test('all but Attention are one setting each, showing something more of what is played', () => {
  for (const entry of CHORD_ARP_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.split('.')[1], v]));
    assert.ok(entry.type === 'ChordPad' ? chordMoves(chordMotionOf(fields)) : arpMoves(arpMotionOf(fields)), entry.slug);
  }
  for (const entry of CHORD_ARP_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('walk').preset.fields, { 'Arp.demo': 'walk' });
  assert.deepEqual(byId('progression').preset.fields, { 'ChordPad.demo': 'progression' });
});

test('a preset file keeps only the words and switches the two know', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'ChordPad.demo': 'jam' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Arp.demo': 'walk', 'Arp.glide': 'yes' }).fields, { 'Arp.demo': 'walk' });
  assert.equal(read({ 'ChordPad.key': 2 }), null, 'its key is not a preset\'s to set');
  assert.equal(read({ 'Arp.running': true }), null, 'nor whether it runs, which plays for real');
  assert.equal(read({ 'Arp.rate': 12 }), null, 'nor how fast');
});

test('refused with the reason: the needle wants the wheel, the keys the piano, a numeral a pad of chords, the rest something that plays', () => {
  const refuses = (slug, type, fields) => chordArpRefuses(byId(slug).preset, make(type, fields));
  assert.equal(refuses('needle', 'ChordPad'), '', 'the wheel is the default');
  assert.match(refuses('needle', 'ChordPad', { layout: 'grid' }), /grid/);
  for (const slug of ['strum-light', 'voice-lines']) {
    assert.match(refuses(slug, 'ChordPad', { showPiano: false }), /piano strip/, slug);
    assert.equal(refuses(slug, 'ChordPad', { layout: 'grid' }), '', `${slug} on a grid`);
  }
  assert.match(refuses('roman-thrown', 'ChordPad', { mode: 'notes' }), /single notes/);
  assert.equal(refuses('chord-thrown', 'ChordPad', { mode: 'notes' }), '', 'a note has a name');
  assert.match(refuses('bloom', 'ChordPad', { editable: false }), /Nothing plays this pad/);
  assert.equal(refuses('bloom', 'ChordPad', { editable: false, demo: 'progression' }), '');
  for (const slug of ['glide', 'comet', 'step-pop', 'gate-light', 'note-thrown']) {
    assert.equal(refuses(slug, 'Arp'), '', `${slug}: an Arp runs by default`);
    assert.match(refuses(slug, 'Arp', { running: false }), /Nothing walks/, slug);
    assert.equal(refuses(slug, 'Arp', { running: false, demo: 'walk' }), '', `${slug}: its Demo walks it`);
  }
  assert.equal(applyPresetPatch(createControl('ChordPad'), byId('glide').preset).patch, null, 'an Arp\'s preset is not a Chord Pad\'s');
  assert.equal(applyPresetPatch(createControl('Arp'), byId('bloom').preset).patch, null, 'nor the other way');
  assert.ok(applyPresetPatch(createControl('Arp'), byId('pulse').preset).patch, 'Attention fits either');
});

test('the showcase: five panels in five sets, each tile its preset\'s control, nothing playing for real', () => {
  assert.deepEqual(CHORD_ARP_PANELS.map(([id]) => id), ['chordarp-attention', 'chordarp-chord', 'chordarp-walk', 'chordarp-words', 'chordarp-demo']);
  const sets = CHORD_ARP_PANELS.map(([, makePanel]) => makePanel().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, makePanel] of CHORD_ARP_PANELS) {
    const panel = makePanel();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('chordarp-'.length);
    for (const arp of panel.controls.filter((c) => c._children.Core.controlType === 'Arp')) assert.equal(arp._children.Arp.running, false, `${id}: ${arp._children.Core.name} is stopped`);
    for (const entry of CHORD_ARP_PRESETS.filter((e) => e.group === group)) {
      const names = group === 'attention' ? [`${pascal(entry.slug)}Pad`, `${pascal(entry.slug)}Arp`] : [pascal(entry.slug)];
      for (const name of names) {
        const control = panel.controls.find((c) => c._children.Core.name === name);
        assert.ok(control, `${id}: ${name}`);
        const type = control._children.Core.controlType;
        for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(control._children[type][path.split('.')[1]], value, `${name}: ${path}`);
        for (const animation of Object.keys(entry.preset.animations)) {
          assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${name}: ${animation} linked`);
        }
        assert.equal(chordArpRefuses(entry.preset, resolveControlForSet(control, set)), '', `${name} fits`);
        const demo = control._children[type].demo;
        if (group === 'attention') assert.equal(demo, 'off', `${name} stands still`);
        else assert.notEqual(demo, 'off', `${name} plays by itself`);
        worn += 1;
      }
    }
  }
  assert.equal(worn, 5 * 2 + 13, 'Attention on a pair, the rest on one each');
  const demo = CHORD_ARP_PANELS.find(([id]) => id === 'chordarp-demo')[1]().controls;
  assert.equal(demo.find((c) => c._children.Core.name === 'ProgressionGrid')._children.ChordPad.layout, 'grid');
  for (const [id, makePanel] of CHORD_ARP_PANELS) {
    const p = makePanel();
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

test('every caption on a Chord Pad and Arp panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, makePanel] of CHORD_ARP_PANELS) {
    const panel = makePanel();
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
