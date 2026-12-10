// The Step Sequencer's presets and showcase panels (utils/stepSequencerPresets.js,
// scripts/componentPanels.js; docs/design/component-presets.md, The Step Sequencer): the catalogue,
// what a file of one keeps, the refusals, and the seven panels, each sequencer wearing its preset,
// walking by the Demo and never Running, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { STEP_SEQUENCER_PRESETS, STEP_SEQUENCER_PRESET_GROUPS } from '../src/CE_Application/utils/stepSequencerPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, stepSequencerRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import {
  BUTTON_PANELS, CHOICE_PANELS, ENVELOPE_PANELS, JOYSTICK_PANELS, KEYBOARD_PANELS, KNOB_PANELS, LCD_PANELS, METER_PANELS, PIXEL_PANELS, SLIDER_PANELS,
  STEP_SEQUENCER_PANELS,
} from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { stepMotionOf, stepMotionMoves } from '../src/CE_Application/utils/stepSequencerMotion.js';
import { stepNotes } from '../src/CE_Application/utils/stepSequencerLayout.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => STEP_SEQUENCER_PRESETS.find((e) => e.slug === slug);
const sequencer = (fields = {}) => {
  const control = createControl('StepSequencer');
  Object.assign(control._children.StepSequencer, fields);
  return control;
};

test('the catalogue: seven groups in order, 24 presets under Step Sequencer, each surviving its own file, after the XY pad', () => {
  assert.deepEqual(STEP_SEQUENCER_PRESET_GROUPS.map((g) => g.id), ['attention', 'playhead', 'trigger', 'grid', 'words', 'edit', 'demo']);
  assert.equal(STEP_SEQUENCER_PRESETS.length, 24);
  assert.equal(new Set(STEP_SEQUENCER_PRESETS.map((e) => e.id)).size, 24, 'no two share an id');
  for (const entry of STEP_SEQUENCER_PRESETS) {
    assert.equal(entry.id, `ce:stepseq:${entry.slug}`);
    assert.equal(entry.preset.category, 'Step Sequencer');
    assert.equal(entry.type, 'StepSequencer');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 80, `${entry.slug}: ${entry.what.length} characters`);
  }
  const at = COMPONENT_PRESETS.findIndex((entry) => entry.component === 'Step Sequencer');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'XY pad', 'after the XY pad');
  assert.equal(COMPONENT_PRESETS[at].groups.reduce((n, g) => n + g.entries.length, 0), 24);
});

test('all but Attention are settings of the StepSequencer section alone, each turning something of the motion on', () => {
  for (const entry of STEP_SEQUENCER_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^StepSequencer\./, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('StepSequencer.'.length), v]));
    assert.ok(stepMotionMoves(stepMotionOf(fields)), entry.slug);
    assert.ok(!('running' in fields) && !('pattern' in fields), `${entry.slug} neither runs nor rewrites the sequence`);
  }
  for (const entry of STEP_SEQUENCER_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('ring').preset.fields, { 'StepSequencer.playheadStyle': 'ring' });
  assert.deepEqual(byId('decay').preset.fields, { 'StepSequencer.trigger': 'decay' });
  assert.deepEqual(byId('run').preset.fields, { 'StepSequencer.demo': true });
});

test('a preset file keeps only the words and switches the Step Sequencer knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'StepSequencer.trigger': 'explode' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'StepSequencer.playheadStyle': 'line', 'StepSequencer.glide': 'yes' }).fields, { 'StepSequencer.playheadStyle': 'line' });
  assert.deepEqual(read({ 'StepSequencer.comet': true, 'StepSequencer.demo': false }).fields, { 'StepSequencer.comet': true, 'StepSequencer.demo': false });
  assert.equal(read({ 'StepSequencer.running': true }), null, 'running it is not a preset\'s to do');
  assert.equal(read({ 'StepSequencer.pattern': { 't0:0': { on: true } } }), null, 'nor its pattern');
  assert.equal(read({ 'StepSequencer.editable': false }), null, 'nor whether a hand may switch its steps');
});

test('a preset that would play on nothing is refused, with the reason', () => {
  const refuses = (slug, fields) => stepSequencerRefuses(byId(slug).preset, sequencer(fields));
  assert.match(refuses('step-pop', { editable: false }), /cannot be/);
  assert.match(refuses('paint-trail', { editable: false }), /cannot be/);
  assert.equal(refuses('step-pop', {}), '');
  assert.match(refuses('velocity-height', { cellForm: 'porthole' }), /shaped/);
  assert.equal(refuses('velocity-height', {}), '');
  assert.match(refuses('beat-flash', { steps: 4, beatEvery: 4 }), /draws none/);
  assert.equal(refuses('beat-flash', { steps: 16, beatEvery: 4 }), '');
  assert.equal(refuses('comet', { running: false, demo: false }), '', 'a stopped sequencer is not refused: Running is as often switched on at play time');
  assert.equal(refuses('pulse', { editable: false, cellForm: 'gear' }), '', 'Attention plays on any sequencer');
  assert.equal(applyPresetPatch(createControl('Knob'), byId('flash').preset).patch, null, 'nor on a knob');
  const bare = sequencer({ editable: false });
  assert.match(applyPresetPatch(bare, byId('step-pop').preset, { drawn: bare }).reason ?? '', /cannot be/, 'and the library says so');
});

const taken = () => new Set([...KNOB_PANELS, ...SLIDER_PANELS, ...BUTTON_PANELS, ...CHOICE_PANELS, ...METER_PANELS, ...LCD_PANELS, ...KEYBOARD_PANELS, ...PIXEL_PANELS,
  ...ENVELOPE_PANELS, ...JOYSTICK_PANELS].map(([, make]) => make().controlSet.id));

test('the showcase: seven panels, each in a set no other component uses, every sequencer wearing its preset', () => {
  assert.deepEqual(STEP_SEQUENCER_PANELS.map(([id]) => id), ['stepseq-attention', 'stepseq-playhead', 'stepseq-trigger', 'stepseq-grid', 'stepseq-words', 'stepseq-edit', 'stepseq-demo']);
  const others = taken();
  const seen = new Set();
  let worn = 0;
  for (const [id, make] of STEP_SEQUENCER_PANELS) {
    const panel = make();
    const set = panel.controlSet.id;
    assert.ok(!others.has(set) && !seen.has(set), `${id}: ${set} is its own`);
    seen.add(set);
    const group = id.slice('stepseq-'.length);
    const entries = STEP_SEQUENCER_PRESETS.filter((e) => e.group === group);
    const shown = panel.controls.filter((c) => c._children.Core.controlType === 'StepSequencer');
    if (group === 'demo') assert.deepEqual(shown.map((c) => c._children.Core.name), ['Run', 'RunPingPong', 'RunRandom']);
    else assert.deepEqual(shown.map((c) => c._children.Core.name), entries.map((e) => pascal(e.slug)), id);
    for (const control of shown) {
      const entry = group === 'demo' ? byId('run') : entries.find((e) => pascal(e.slug) === control._children.Core.name);
      const seq = control._children.StepSequencer;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(seq[path.slice('StepSequencer.'.length)], value, `${control._children.Core.name}: ${path}`);
      for (const name of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${name} linked`);
      }
      assert.equal(stepSequencerRefuses(entry.preset, resolveControlForSet(control, getControlSet(set))), '', entry.slug);
      // Nothing a showcase opens plays a note: it walks by the Demo or stands still, never Running.
      assert.notEqual(seq.running, true, `${control._children.Core.name} is not Running`);
      assert.equal(seq.demo === true, group !== 'attention', `${control._children.Core.name}: ${group === 'attention' ? 'stands still' : 'walks by the Demo'}`);
      assert.ok(Array.from({ length: 16 }, (_, step) => stepNotes(control, step).length).some(Boolean), `${control._children.Core.name} has a pattern to play`);
      worn += 1;
    }
    // It carries what its controls follow: a preset's animations, or the settings it set (utils/presetSettings.js).
    const animated = entries.filter((e) => Object.keys(e.preset.animations).length || Object.keys(e.preset.fields ?? {}).length).map((e) => e.id).sort();
    assert.deepEqual((panel.animationPresets ?? []).map((p) => p.id).sort(), animated, `${id} carries what it wears`);
  }
  assert.equal(worn, 26, '23 presets a sequencer each, and the Demo on three');
});

test('the Demo walks three ways; velocity as height keeps square cells against its set; the scripts name what is there', () => {
  const panel = (id) => STEP_SEQUENCER_PANELS.find(([key]) => key === id)[1]();
  const demo = panel('stepseq-demo');
  assert.deepEqual(demo.controls.filter((c) => c._children.Core.controlType === 'StepSequencer').map((c) => c._children.StepSequencer.direction), ['forward', 'pingpong', 'random']);
  const grid = panel('stepseq-grid');
  const tall = grid.controls.find((c) => c._children.Core.name === 'VelocityHeight');
  assert.equal(resolveControlForSet(tall, getControlSet(grid.controlSet.id))._children.StepSequencer.cellForm, 'rect');
  for (const [id, make] of STEP_SEQUENCER_PANELS) {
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

test('every caption on a Step Sequencer panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of STEP_SEQUENCER_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 26 * 3, `${captions} captions`);
});
