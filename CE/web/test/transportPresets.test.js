// The Transport's presets and showcase panels (utils/transportPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Transport): the catalogue, what a file of one keeps, the
// refusals, and the five panels, each tile a transport wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { TRANSPORT_PRESETS, TRANSPORT_PRESET_GROUPS } from '../src/CE_Application/utils/transportPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, transportRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { TRANSPORT_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { transportMotionOf, transportMoves } from '../src/CE_Application/utils/transportMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => TRANSPORT_PRESETS.find((e) => e.slug === slug);
const transport = (fields = {}) => {
  const control = createControl('Transport');
  Object.assign(control._children.Transport, fields);
  return control;
};

test('the catalogue: five groups in order, 17 presets under Transport, each surviving its own file, after the Note Ribbon', () => {
  assert.deepEqual(TRANSPORT_PRESET_GROUPS.map((g) => g.id), ['attention', 'beat', 'position', 'tempo', 'demo']);
  assert.equal(TRANSPORT_PRESETS.length, 17);
  for (const entry of TRANSPORT_PRESETS) {
    assert.equal(entry.id, `ce:transport:${entry.slug}`);
    assert.equal(entry.preset.category, 'Transport');
    assert.equal(entry.type, 'Transport');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Transport');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Note Ribbon', 'after the Note Ribbon');
});

test('all but Attention are one setting of the Transport section, none of it the clock', () => {
  for (const entry of TRANSPORT_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Transport.'.length), v]));
    assert.ok(transportMoves(transportMotionOf(fields)), entry.slug);
    assert.ok(!['bpm', 'swing', 'source', 'loopEnabled', 'countInBars', 'runOnLoad', 'clockOut'].some((key) => key in fields), `${entry.slug} changes how it draws, not the clock`);
  }
  for (const entry of TRANSPORT_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('count-in-and-run').preset.fields, { 'Transport.demo': 'countin' });
});

test('a preset file keeps only the words and switches the transport knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Transport.demo': 'jog' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Transport.demo': 'run', 'Transport.pendulum': 'yes' }).fields, { 'Transport.demo': 'run' });
  assert.equal(read({ 'Transport.bpm': 140 }), null, 'its tempo is not a preset\'s to set');
  assert.equal(read({ 'Transport.runOnLoad': true }), null, 'nor whether it runs');
});

test('refused with the reason: a loop it keeps, a count-in, a swing, a readout to roll', () => {
  const refuses = (slug, fields) => transportRefuses(byId(slug).preset, transport(fields));
  assert.match(refuses('loop-sweep'), /has none/);
  assert.equal(refuses('loop-sweep', { loopEnabled: true }), '');
  assert.match(refuses('loop-sweep', { loopEnabled: true, source: 'external' }), /follows another clock/);
  assert.match(refuses('count-in-thrown'), /counts none in/);
  assert.equal(refuses('count-in-thrown', { countInBars: 1 }), '');
  assert.equal(refuses('count-in-thrown', { demo: 'countin' }), '', 'its Demo counts one in');
  assert.match(refuses('swing-lean'), /plays straight/);
  assert.equal(refuses('swing-lean', { swing: 0.4 }), '');
  assert.match(refuses('bar-odometer', { showPosition: false }), /hides it/);
  for (const slug of ['beat-flash', 'beat-lamps', 'pendulum', 'downbeat-ring', 'bar-progress', 'tempo-pulse', 'run', 'count-in-and-run', 'pulse']) {
    assert.equal(refuses(slug, { editable: false }), '', `${slug}: Play, a script, a host or the Demo runs it`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('pendulum').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a transport wearing its preset, set up to show it', () => {
  assert.deepEqual(TRANSPORT_PANELS.map(([id]) => id), ['transport-attention', 'transport-beat', 'transport-position', 'transport-tempo', 'transport-demo']);
  const sets = TRANSPORT_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of TRANSPORT_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('transport-'.length);
    for (const entry of TRANSPORT_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const t = control._children.Transport;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(t[path.slice('Transport.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(transportRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.notEqual(t.runOnLoad, true, `${entry.slug}: the real clock is not started by the panel`);
      if (group === 'attention') assert.equal(t.demo, 'off', `${entry.slug} stands still`);
      else assert.notEqual(t.demo, 'off', `${entry.slug} runs a Demo clock`);
      worn += 1;
    }
  }
  assert.equal(worn, 17);
  for (const [id, make] of TRANSPORT_PANELS) {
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

test('every caption on a Transport panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of TRANSPORT_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 17 * 3, `${captions} captions`);
});
