// The Envelope's presets and showcase panels (utils/envelopePresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Envelope): the catalogue, what a file of one keeps, the
// refusals, and the six panels, each envelope wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { ENVELOPE_PRESETS, ENVELOPE_PRESET_GROUPS } from '../src/CE_Application/utils/envelopePresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, envelopeRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import {
  BUTTON_PANELS, CHOICE_PANELS, ENVELOPE_PANELS, KEYBOARD_PANELS, KNOB_PANELS, LCD_PANELS, METER_PANELS, PIXEL_PANELS, SLIDER_PANELS,
} from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { envelopeMotionOf, envelopeRuns } from '../src/CE_Application/utils/envelopeMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => ENVELOPE_PRESETS.find((e) => e.slug === slug);
const envelope = (fields = {}) => {
  const control = createControl('Envelope');
  Object.assign(control._children.Envelope, fields);
  return control;
};

test('the catalogue: six groups in order, 24 presets under Envelope, each surviving its own file, after the Pixel Display', () => {
  assert.deepEqual(ENVELOPE_PRESET_GROUPS.map((g) => g.id), ['attention', 'play', 'trace', 'stages', 'shape', 'edit']);
  assert.equal(ENVELOPE_PRESETS.length, 24);
  for (const entry of ENVELOPE_PRESETS) {
    assert.equal(entry.id, `ce:envelope:${entry.slug}`);
    assert.equal(entry.preset.category, 'Envelope');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    // A caption fits two lines under its tile.
    assert.ok(entry.what.length <= 80, `${entry.slug}: ${entry.what.length} characters`);
  }
  const at = COMPONENT_PRESETS.findIndex((entry) => entry.component === 'Envelope');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Pixel Display', 'after the Pixel Display');
  assert.equal(COMPONENT_PRESETS[at].groups.reduce((n, g) => n + g.entries.length, 0), 24);
});

test('all but Attention are settings of the Envelope section alone; the playing ones draw a playhead', () => {
  for (const entry of ENVELOPE_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^Envelope\./, entry.slug);
  }
  for (const entry of ENVELOPE_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  for (const entry of ENVELOPE_PRESETS.filter((e) => e.group === 'play')) assert.equal(entry.preset.fields['Envelope.showPlayhead'], true, entry.slug);
  assert.deepEqual(byId('loop-while-held').preset.fields, { 'Envelope.playOn': 'notes', 'Envelope.holdMode': 'loop', 'Envelope.showPlayhead': true });
  assert.deepEqual(byId('morph').preset.fields, { 'Envelope.morphMs': 280 });
});

test('a preset file keeps only words, ranges and switches the Envelope knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Envelope.trace': 'sparkle' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Envelope.morphMs': 90000 }).fields, { 'Envelope.morphMs': 2000 });
  assert.deepEqual(read({ 'Envelope.playOn': 'notes', 'Envelope.legato': 'yes' }).fields, { 'Envelope.playOn': 'notes' });
  assert.deepEqual(read({ 'Envelope.holdMode': 'loop', 'Envelope.ghost': true }).fields, { 'Envelope.holdMode': 'loop', 'Envelope.ghost': true });
  assert.equal(read({ 'Envelope.points': [] }), null, 'its shape is not a preset\'s to set');
});

test('a preset that would play on nothing is refused, with the reason', () => {
  const refuses = (slug, fields) => envelopeRefuses(byId(slug).preset, envelope(fields));
  assert.match(refuses('comet', { showPlayhead: false }), /draws none/);
  assert.equal(refuses('comet', { showPlayhead: true }), '', 'a playhead driven by another control has a look too');
  assert.equal(refuses('sweep-fill', { demo: true, showPlayhead: false }), '', 'it runs, so it draws one');
  assert.match(refuses('light-the-stage', { showPlayhead: true }), /does not run/);
  assert.equal(refuses('stage-names', { playOn: 'notes' }), '');
  assert.match(refuses('loop-while-held', { sustainIndex: -1 }), /has none/);
  assert.equal(refuses('loop-while-held', { sustainIndex: 2 }), '', 'its own playOn makes it run');
  assert.match(refuses('sustain-breath', { demo: true, sustainIndex: -1 }), /sustain point/);
  assert.match(refuses('drag-readout', { editable: false }), /cannot be/);
  assert.equal(refuses('drag-readout', {}), '');
  assert.equal(refuses('pulse', {}), '', 'Attention plays on any envelope');
  // And an Envelope preset on a knob: it has no Envelope section to set.
  assert.equal(applyPresetPatch(createControl('Knob'), byId('comet').preset).patch, null);
  const bare = envelope({ showPlayhead: false });
  assert.match(applyPresetPatch(bare, byId('comet').preset, { drawn: bare }).reason ?? '', /draws none/, 'and the library says so');
});

const taken = () => new Set([...KNOB_PANELS, ...SLIDER_PANELS, ...BUTTON_PANELS, ...CHOICE_PANELS, ...METER_PANELS, ...LCD_PANELS, ...KEYBOARD_PANELS, ...PIXEL_PANELS].map(([, make]) => make().controlSet.id));

test('the showcase: six panels, each in a set no other component uses, every envelope wearing its preset', () => {
  assert.deepEqual(ENVELOPE_PANELS.map(([id]) => id), ['envelope-attention', 'envelope-play', 'envelope-trace', 'envelope-stages', 'envelope-shape', 'envelope-edit']);
  const others = taken();
  const seen = new Set();
  let shownCount = 0;
  for (const [id, make] of ENVELOPE_PANELS) {
    const panel = make();
    const set = panel.controlSet.id;
    assert.ok(!others.has(set) && !seen.has(set), `${id}: ${set} is its own`);
    seen.add(set);
    const group = id.slice('envelope-'.length);
    const entries = ENVELOPE_PRESETS.filter((e) => e.group === group);
    const shown = panel.controls.filter((c) => c._children.Core.controlType === 'Envelope');
    assert.deepEqual(shown.map((c) => c._children.Core.name), entries.map((e) => pascal(e.slug)), id);
    for (const entry of entries) {
      const env = shown.find((c) => c._children.Core.name === pascal(entry.slug));
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(env._children.Envelope[path.slice('Envelope.'.length)], value, `${entry.slug}: ${path}`);
      for (const name of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(env._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${name} linked`);
      }
      assert.equal(envelopeRefuses(entry.preset, resolveControlForSet(env, getControlSet(set))), '', entry.slug);
      // Trace, Stages and Play run in Preview by themselves (the Demo; Run on notes too), and none
      // has a value bound to it: it draws, and has nothing to send.
      const motion = envelopeMotionOf(env._children.Envelope);
      if (['play', 'trace', 'stages'].includes(group)) assert.ok(envelopeRuns(motion), `${entry.slug} runs`);
      else assert.ok(!envelopeRuns(motion), `${entry.slug} waits for its own trigger`);
      assert.ok(!env._children.Envelope.phaseSourceId, entry.slug);
      shownCount += 1;
    }
    // It carries what its controls follow: a preset's animations, or the settings it set (utils/presetSettings.js).
    const animated = entries.filter((e) => Object.keys(e.preset.animations).length || Object.keys(e.preset.fields ?? {}).length).map((e) => e.id).sort();
    assert.deepEqual((panel.animationPresets ?? []).map((p) => p.id).sort(), animated, `${id} carries what it wears`);
  }
  assert.equal(shownCount, 24);
});

test('the Play panel has a keyboard to play; the Stages panel names its stages on a DAHDSR; the scripts name what is there', () => {
  const panel = (id) => ENVELOPE_PANELS.find(([key]) => key === id)[1]();
  const play = panel('envelope-play');
  assert.ok(play.controls.some((c) => c._children.Core.controlType === 'Keyboard'));
  const stages = panel('envelope-stages');
  const names = stages.controls.find((c) => c._children.Core.name === 'StageNames')._children.Envelope;
  assert.equal(names.points.length, 6);
  assert.equal(names.sustainIndex, 4);
  for (const [id, make] of ENVELOPE_PANELS) {
    const p = make();
    const controls = new Set(p.controls.map((c) => c._children.Core.name));
    for (const script of p.scripts ?? []) {
      for (const [, name] of script.source.matchAll(/'([A-Z][A-Za-z]+)'/g)) assert.ok(controls.has(name), `${id} ${script.name}: ${name}`);
      for (const [, list] of script.source.matchAll(/for \(const \w+ of (\[[^\]]*\])\)/g)) {
        for (const name of JSON.parse(list.replace(/'/g, '"'))) assert.ok(controls.has(name), `${id} ${script.name}: ${name}`);
      }
    }
  }
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on an Envelope panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of ENVELOPE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 24 * 3, `${captions} captions`);
});
