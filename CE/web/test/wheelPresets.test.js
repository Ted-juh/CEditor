// The pitch and mod wheels' presets and showcase panels (utils/wheelPresets.js,
// scripts/componentPanels.js; docs/design/component-presets.md, The pitch and mod wheels): the
// catalogue, what a file of one keeps, the refusals on the two wheels and the touch strip, and the six
// panels, each tile a pair wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { WHEEL_PRESETS, WHEEL_PRESET_GROUPS } from '../src/CE_Application/utils/wheelPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, wheelRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { WHEEL_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { wheelMotionOf, wheelMoves } from '../src/CE_Application/utils/wheelMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => WHEEL_PRESETS.find((e) => e.slug === slug);
const wheel = (type, fields = {}) => {
  const control = createControl(type);
  Object.assign(control._children.Ribbon, fields);
  return control;
};

test('the catalogue: six groups in order, 22 presets under Pitch and mod wheels, each surviving its own file, last after the Step Sequencer', () => {
  assert.deepEqual(WHEEL_PRESET_GROUPS.map((g) => g.id), ['attention', 'wheel', 'light', 'readout', 'trace', 'demo']);
  assert.equal(WHEEL_PRESETS.length, 22);
  for (const entry of WHEEL_PRESETS) {
    assert.equal(entry.id, `ce:wheel:${entry.slug}`);
    assert.equal(entry.preset.category, 'Pitch and mod wheels');
    assert.ok(['PitchWheel', 'ModWheel'].includes(entry.type), entry.slug);
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Pitch and mod wheels');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Step Sequencer', 'after the Step Sequencer');
  assert.equal(COMPONENT_PRESETS[at].groups.reduce((n, g) => n + g.entries.length, 0), 22);
});

test('all but Attention are settings of the Ribbon section alone, each turning something of the motion on', () => {
  for (const entry of WHEEL_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^Ribbon\./, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Ribbon.'.length), v]));
    assert.ok(wheelMoves(wheelMotionOf(fields)), entry.slug);
    assert.ok(!['value', 'bipolar', 'returnMode', 'style', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it is`);
  }
  for (const entry of WHEEL_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('semitones').preset.fields, { 'Ribbon.showValue': true, 'Ribbon.readoutUnit': 'semitones' });
  assert.deepEqual(byId('vibrato').preset.fields, { 'Ribbon.demo': 'vibrato' });
});

test('a preset file keeps only the words and switches the wheels know', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Ribbon.demo': 'wobble' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Ribbon.readoutUnit': 'midi', 'Ribbon.echo': 'yes' }).fields, { 'Ribbon.readoutUnit': 'midi' });
  assert.deepEqual(read({ 'Ribbon.ticks': true, 'Ribbon.showValue': true }).fields, { 'Ribbon.ticks': true, 'Ribbon.showValue': true });
  assert.equal(read({ 'Ribbon.value': 1 }), null, 'its value is not a preset\'s to set');
  assert.equal(read({ 'Ribbon.returnMode': 'none' }), null, 'nor its spring');
  assert.equal(read({ 'Ribbon.bendRange': 12 }), null, 'nor its bend range, which is the synth\'s');
});

test('refused with the reason: a spring for what plays at rest, a bend for semitones, a wheel for what turns', () => {
  const refuses = (slug, type, fields) => wheelRefuses(byId(slug).preset, wheel(type, fields));
  for (const slug of ['settle', 'centre-lamp', 'detent-tick']) {
    assert.match(refuses(slug, 'ModWheel'), /stays where it is left/, slug);
    assert.equal(refuses(slug, 'PitchWheel'), '', slug);
    assert.equal(refuses(slug, 'ModWheel', { returnMode: 'min' }), '', `${slug}: a sprung mod wheel rests too`);
  }
  assert.match(refuses('semitones', 'ModWheel'), /Bipolar/);
  assert.equal(refuses('semitones', 'PitchWheel'), '');
  assert.match(refuses('rolling-ridges', 'Ribbon'), /flat strip/);
  assert.match(refuses('lift', 'Ribbon'), /flat strip/);
  assert.match(refuses('rolling-ridges', 'PitchWheel', { style: 'wheel3d' }), /rolls already/);
  assert.equal(refuses('rolling-ridges', 'ModWheel', { style: 'wheel' }), '');
  assert.match(refuses('values-thrown', 'ModWheel', { editable: false }), /no hand/);
  for (const slug of ['bend-light', 'fill-rail', 'led-ladder', 'midi-value', 'bend-arc', 'echo', 'ticks', 'swell', 'pulse']) {
    assert.equal(refuses(slug, 'Ribbon'), '', `${slug} fits the touch strip`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('ticks').preset).patch, null, 'nor on a knob');
});

test('the showcase: six panels in six sets, each tile a pitch and a mod wheel wearing its preset, the pitch wheel alone where the mod refuses it', () => {
  assert.deepEqual(WHEEL_PANELS.map(([id]) => id), ['wheel-attention', 'wheel-wheel', 'wheel-light', 'wheel-readout', 'wheel-trace', 'wheel-demo']);
  const sets = WHEEL_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 6, `each its own set among the wheels: ${sets.join(', ')}`);
  let worn = 0;
  for (const [id, make] of WHEEL_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('wheel-'.length);
    for (const entry of WHEEL_PRESETS.filter((e) => e.group === group)) {
      const name = pascal(entry.slug);
      const pair = panel.controls.filter((c) => c._children.Core.name === `${name}Pitch` || c._children.Core.name === `${name}Mod`);
      const alone = ['settle', 'centre-lamp', 'detent-tick', 'semitones'].includes(entry.slug);
      assert.deepEqual(pair.map((c) => c._children.Core.controlType), alone ? ['PitchWheel'] : ['PitchWheel', 'ModWheel'], `${id} ${name}`);
      for (const control of pair) {
        for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(control._children.Ribbon[path.slice('Ribbon.'.length)], value, `${control._children.Core.name}: ${path}`);
        for (const animation of Object.keys(entry.preset.animations)) {
          assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
        }
        assert.equal(wheelRefuses(entry.preset, resolveControlForSet(control, set)), '', `${control._children.Core.name} fits`);
        assert.deepEqual(control._children.DeviceBindings?.bindings ?? [], [], `${control._children.Core.name} sends nothing`);
        worn += 1;
      }
    }
  }
  assert.equal(worn, 40, '22 presets, 18 of them on a pair');
});

test('what waits for a hand has no Demo; the rest move by themselves; the scripts name what is there', () => {
  const all = WHEEL_PANELS.flatMap(([, make]) => make().controls);
  const demo = (name) => all.find((c) => c._children.Core.name === name)._children.Ribbon.demo;
  for (const name of ['SettlePitch', 'LiftPitch', 'LiftMod', 'CentreLampPitch', 'ValuesThrownPitch', 'ValuesThrownMod', 'PulsePitch']) assert.equal(demo(name), 'off', name);
  for (const name of ['RollingRidgesMod', 'BendLightPitch', 'FillRailMod', 'SemitonesPitch', 'EchoMod', 'TicksPitch', 'SweepMod']) assert.notEqual(demo(name), 'off', name);
  for (const [id, make] of WHEEL_PANELS) {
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

test('every caption on a wheel panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of WHEEL_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 22 * 3, `${captions} captions`);
});
