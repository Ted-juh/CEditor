// The XY pad's presets and showcase panels (utils/joystickPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The XY pad): the catalogue, what a file of one keeps, the
// refusals, and the seven panels, each pad wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { JOYSTICK_PRESETS, JOYSTICK_PRESET_GROUPS } from '../src/CE_Application/utils/joystickPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, joystickRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import {
  BUTTON_PANELS, CHOICE_PANELS, ENVELOPE_PANELS, JOYSTICK_PANELS, KEYBOARD_PANELS, KNOB_PANELS, LCD_PANELS, METER_PANELS, PIXEL_PANELS, SLIDER_PANELS,
  STEP_SEQUENCER_PANELS,
} from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { joystickMotionOf, joystickMoves } from '../src/CE_Application/utils/joystickMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => JOYSTICK_PRESETS.find((e) => e.slug === slug);
const pad = (fields = {}) => {
  const control = createControl('VectorJoystick');
  Object.assign(control._children.Joystick, fields);
  return control;
};

test('the catalogue: seven groups in order, 29 presets under XY pad, each surviving its own file, after the Envelope', () => {
  assert.deepEqual(JOYSTICK_PRESET_GROUPS.map((g) => g.id), ['attention', 'puck', 'trail', 'field', 'corners', 'readout', 'demo']);
  assert.equal(JOYSTICK_PRESETS.length, 29);
  for (const entry of JOYSTICK_PRESETS) {
    assert.equal(entry.id, `ce:joystick:${entry.slug}`);
    assert.equal(entry.preset.category, 'XY pad');
    assert.equal(entry.type, 'VectorJoystick');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    // A caption fits two lines under its tile.
    assert.ok(entry.what.length <= 80, `${entry.slug}: ${entry.what.length} characters`);
  }
  const at = COMPONENT_PRESETS.findIndex((entry) => entry.component === 'XY pad');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Envelope', 'after the Envelope');
  assert.equal(COMPONENT_PRESETS[at].groups.reduce((n, g) => n + g.entries.length, 0), 29);
});

test('all but Attention are settings of the Joystick section alone, each turning on what its caption says', () => {
  for (const entry of JOYSTICK_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^Joystick\./, entry.slug);
    // Applied to a plain pad, it moves: something of the motion is on.
    assert.ok(joystickMoves(joystickMotionOf(Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Joystick.'.length), v])))), entry.slug);
  }
  for (const entry of JOYSTICK_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  for (const entry of JOYSTICK_PRESETS.filter((e) => e.group === 'trail')) assert.equal(entry.preset.fields['Joystick.showTrail'], true, entry.slug);
  assert.deepEqual(byId('comet').preset.fields, { 'Joystick.showTrail': true, 'Joystick.trailStyle': 'comet' });
  assert.deepEqual(byId('figure-eight').preset.fields, { 'Joystick.demo': 'figure8' });
});

test('a preset file keeps only the words and switches the XY pad knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Joystick.trailStyle': 'sparkle' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Joystick.demo': 'scribble', 'Joystick.settle': 'yes' }).fields, { 'Joystick.demo': 'scribble' });
  assert.deepEqual(read({ 'Joystick.litGrid': true, 'Joystick.rulers': false }).fields, { 'Joystick.litGrid': true, 'Joystick.rulers': false });
  assert.equal(read({ 'Joystick.x': 0.2 }), null, 'its value is not a preset\'s to set');
  assert.equal(read({ 'Joystick.xName': 'Cutoff' }), null, 'nor its names');
});

test('a preset that would play on nothing is refused, with the reason', () => {
  const refuses = (slug, fields) => joystickRefuses(byId(slug).preset, pad(fields));
  assert.match(refuses('corner-weights', { showCorners: false }), /hides them/);
  assert.equal(refuses('corner-weights', {}), '');
  assert.match(refuses('lit-grid', { showGrid: false }), /draws none/);
  assert.match(refuses('grid-ripple', { showGrid: false }), /draws none/, 'the grid first');
  assert.match(refuses('grid-ripple', { editable: false }), /no hand/);
  assert.match(refuses('touch-ripple', { editable: false }), /no hand/);
  assert.match(refuses('values-thrown', { editable: false }), /no hand/);
  assert.match(refuses('stretch', { editable: false }), /nothing moves/);
  assert.equal(refuses('stretch', { editable: false, demo: 'circle' }), '', 'a demo moves it fast enough');
  assert.equal(refuses('circle', { editable: false }), '', 'a demo needs no hand');
  assert.equal(refuses('pulse', { showCorners: false, showGrid: false, editable: false }), '', 'Attention plays on any pad');
  // And an XY pad preset on a knob: it has no Joystick section to set.
  assert.equal(applyPresetPatch(createControl('Knob'), byId('comet').preset).patch, null);
  const bare = pad({ showCorners: false });
  assert.match(applyPresetPatch(bare, byId('nearest-corner').preset, { drawn: bare }).reason ?? '', /hides them/, 'and the library says so');
});

const taken = () => new Set([...KNOB_PANELS, ...SLIDER_PANELS, ...BUTTON_PANELS, ...CHOICE_PANELS, ...METER_PANELS, ...LCD_PANELS, ...KEYBOARD_PANELS, ...PIXEL_PANELS, ...ENVELOPE_PANELS, ...STEP_SEQUENCER_PANELS]
  .map(([, make]) => make().controlSet.id));

test('the showcase: seven panels, each in a set no other component uses, every pad wearing its preset', () => {
  assert.deepEqual(JOYSTICK_PANELS.map(([id]) => id), ['joystick-attention', 'joystick-puck', 'joystick-trail', 'joystick-field', 'joystick-corners', 'joystick-readout', 'joystick-demo']);
  const others = taken();
  const seen = new Set();
  let shownCount = 0;
  for (const [id, make] of JOYSTICK_PANELS) {
    const panel = make();
    const set = panel.controlSet.id;
    assert.ok(!others.has(set) && !seen.has(set), `${id}: ${set} is its own`);
    seen.add(set);
    const group = id.slice('joystick-'.length);
    const entries = JOYSTICK_PRESETS.filter((e) => e.group === group);
    const shown = panel.controls.filter((c) => c._children.Core.controlType === 'VectorJoystick');
    assert.deepEqual(shown.map((c) => c._children.Core.name), entries.map((e) => pascal(e.slug)), id);
    for (const entry of entries) {
      const control = shown.find((c) => c._children.Core.name === pascal(entry.slug));
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(control._children.Joystick[path.slice('Joystick.'.length)], value, `${entry.slug}: ${path}`);
      for (const name of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${name} linked`);
      }
      assert.equal(joystickRefuses(entry.preset, resolveControlForSet(control, getControlSet(set))), '', entry.slug);
      // Nothing on a showcase pad is bound: it draws, and has nothing to send.
      assert.deepEqual(control._children.DeviceBindings?.bindings ?? [], [], entry.slug);
      shownCount += 1;
    }
    // It carries what its controls follow: a preset's animations, or the settings it set (utils/presetSettings.js).
    const animated = entries.filter((e) => Object.keys(e.preset.animations).length || Object.keys(e.preset.fields ?? {}).length).map((e) => e.id).sort();
    assert.deepEqual((panel.animationPresets ?? []).map((p) => p.id).sort(), animated, `${id} carries what it wears`);
  }
  assert.equal(shownCount, 29);
});

test('the pads that show what moves have a demo of their own; the ones under the hand wait for it', () => {
  const panel = (id) => JOYSTICK_PANELS.find(([key]) => key === id)[1]();
  const demo = (p, name) => p.controls.find((c) => c._children.Core.name === name)._children.Joystick.demo;
  const trail = panel('joystick-trail');
  for (const name of ['Comet', 'Ribbon', 'Dots', 'Echo', 'Ink']) assert.notEqual(demo(trail, name), 'off', name);
  const puck = panel('joystick-puck');
  for (const name of ['GrowUnderHand', 'TouchRipple', 'HeldGlow', 'Settle']) assert.equal(demo(puck, name), 'off', name);
  assert.equal(puck.controls.find((c) => c._children.Core.name === 'Settle')._children.Joystick.returnMode, 'center', 'Settle springs back to rest');
  const corners = panel('joystick-corners');
  assert.deepEqual(corners.controls.find((c) => c._children.Core.name === 'NearestCorner')._children.Joystick.cornerLabels, ['SAW', 'SQR', 'TRI', 'SIN']);
  const readout = panel('joystick-readout');
  const names = readout.controls.find((c) => c._children.Core.name === 'AxisNames')._children.Joystick;
  assert.deepEqual([names.xName, names.yName], ['Cutoff', 'Resonance']);
  for (const [id, make] of JOYSTICK_PANELS) {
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

test('every caption on an XY pad panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of JOYSTICK_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 29 * 3, `${captions} captions`);
});
