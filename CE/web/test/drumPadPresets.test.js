// The Drum Pads' presets and showcase panels (utils/drumPadPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Drum Pads): the catalogue, what a file of one keeps, the
// refusals, and the six panels, each tile a grid wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { DRUM_PAD_PRESETS, DRUM_PAD_PRESET_GROUPS } from '../src/CE_Application/utils/drumPadPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, drumPadRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { DRUM_PAD_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { drumMotionOf, drumMotionMoves } from '../src/CE_Application/utils/drumPadMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => DRUM_PAD_PRESETS.find((e) => e.slug === slug);
const pads = (fields = {}) => {
  const control = createControl('DrumPads');
  Object.assign(control._children.DrumPads, fields);
  return control;
};

test('the catalogue: six groups in order, 21 presets under Drum Pads, each surviving its own file, after the wheels', () => {
  assert.deepEqual(DRUM_PAD_PRESET_GROUPS.map((g) => g.id), ['attention', 'strike', 'light', 'roll', 'words', 'demo']);
  assert.equal(DRUM_PAD_PRESETS.length, 21);
  for (const entry of DRUM_PAD_PRESETS) {
    assert.equal(entry.id, `ce:drumpads:${entry.slug}`);
    assert.equal(entry.preset.category, 'Drum Pads');
    assert.equal(entry.type, 'DrumPads');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Drum Pads');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Pitch and mod wheels', 'after the wheels');
  assert.equal(COMPONENT_PRESETS[at].groups.reduce((n, g) => n + g.entries.length, 0), 21);
});

test('all but Attention are settings of the DrumPads section alone, each turning one thing of the motion on', () => {
  for (const entry of DRUM_PAD_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^DrumPads\./, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('DrumPads.'.length), v]));
    assert.ok(drumMotionMoves(drumMotionOf(fields)), entry.slug);
  }
  for (const entry of DRUM_PAD_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('four-on-the-floor').preset.fields, { 'DrumPads.demo': 'four' });
  assert.deepEqual(byId('flam').preset.fields, { 'DrumPads.flamFlash': true });
});

test('a preset file keeps only the words and switches the pads know', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'DrumPads.demo': 'samba' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'DrumPads.demo': 'breakbeat', 'DrumPads.flash': 'yes' }).fields, { 'DrumPads.demo': 'breakbeat' });
  assert.deepEqual(read({ 'DrumPads.heat': true, 'DrumPads.splash': false }).fields, { 'DrumPads.heat': true, 'DrumPads.splash': false });
  assert.equal(read({ 'DrumPads.velocity': 64 }), null, 'how hard it plays is not a preset\'s to set');
  assert.equal(read({ 'DrumPads.map': 'chromatic' }), null, 'nor what it plays');
  assert.equal(read({ 'DrumPads.zones': true }), null, 'nor what its corners do');
});

test('refused with the reason: nothing to strike it, nothing that rolls, flams or chokes, a velocity that never varies, no header', () => {
  const refuses = (slug, fields) => drumPadRefuses(byId(slug).preset, pads(fields));
  for (const slug of ['flash', 'ripple', 'press', 'splash', 'afterglow', 'heat', 'name-thrown', 'velocity-thrown', 'header-ticker']) {
    assert.equal(refuses(slug), '', `${slug} on a grid a hand plays`);
    assert.match(refuses(slug, { editable: false }), /Nothing strikes these pads/, slug);
    assert.equal(refuses(slug, { editable: false, demo: 'rock' }), '', `${slug}: a Demo strikes it`);
  }
  assert.match(refuses('roll-strobe'), /Nothing on this grid rolls/);
  assert.equal(refuses('roll-strobe', { pads: [{ roll: true }] }), '');
  assert.equal(refuses('roll-strobe', { zones: true, cornerTopLeft: 'roll' }), '');
  assert.match(refuses('roll-strobe', { pads: [{ roll: true }], mode: 'oneShot' }), /rolls/, 'a one-shot never rolls');
  assert.equal(refuses('roll-strobe', { demo: 'breakbeat' }), '', 'the Demo rolls');
  assert.match(refuses('flam'), /flams/);
  assert.equal(refuses('flam', { zones: true, cornerBottomLeft: 'flam' }), '');
  assert.equal(refuses('choke-snuff'), '', 'the GM kit\'s hats choke each other');
  assert.match(refuses('choke-snuff', { map: 'chromatic' }), /choke each other/);
  assert.match(refuses('velocity-light'), /as hard as the next/);
  assert.equal(refuses('velocity-light', { velocityFrom: 'position' }), '');
  assert.equal(refuses('velocity-light', { zones: true, cornerTopRight: 'accent' }), '', 'an accent corner varies it');
  assert.match(refuses('header-ticker', { showHeader: false, demo: 'rock' }), /header/);
  for (const slug of ['rock', 'breakbeat', 'four-on-the-floor', 'pulse']) assert.equal(refuses(slug, { editable: false }), '', slug);
  assert.equal(applyPresetPatch(createControl('Knob'), byId('heat').preset).patch, null, 'nor on a knob');
});

test('the showcase: six panels in six sets, each tile a grid wearing its preset, set up to show it', () => {
  assert.deepEqual(DRUM_PAD_PANELS.map(([id]) => id), ['drumpads-attention', 'drumpads-strike', 'drumpads-light', 'drumpads-roll', 'drumpads-words', 'drumpads-demo']);
  const sets = DRUM_PAD_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 6, `each its own set among the drum pads: ${sets.join(', ')}`);
  let worn = 0;
  for (const [id, make] of DRUM_PAD_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('drumpads-'.length);
    for (const entry of DRUM_PAD_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      assert.equal(control._children.Core.controlType, 'DrumPads');
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(control._children.DrumPads[path.slice('DrumPads.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(drumPadRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      const demo = control._children.DrumPads.demo;
      if (group === 'attention') assert.equal(demo, 'off', `${entry.slug} stands still`);
      else assert.notEqual(demo, 'off', `${entry.slug} strikes a groove by itself`);
      worn += 1;
    }
  }
  assert.equal(worn, 21);
  const roll = DRUM_PAD_PANELS.find(([id]) => id === 'drumpads-roll')[1]().controls;
  assert.equal(roll.find((c) => c._children.Core.name === 'RollStrobe')._children.DrumPads.pads[6].roll, true, 'the closed hat rolls under a hand');
  assert.equal(roll.find((c) => c._children.Core.name === 'Flam')._children.DrumPads.cornerBottomLeft, 'flam', 'a corner flams under a hand');
  for (const [id, make] of DRUM_PAD_PANELS) {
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

test('every caption on a drum pads panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of DRUM_PAD_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 21 * 3, `${captions} captions`);
});
