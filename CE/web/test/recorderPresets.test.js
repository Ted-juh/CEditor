// The Looper's presets and showcase panels (utils/recorderPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Looper): the catalogue, what a file of one keeps, the refusals,
// and the five panels, each tile a looper wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { RECORDER_PRESETS, RECORDER_PRESET_GROUPS } from '../src/CE_Application/utils/recorderPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, recorderRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { RECORDER_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { recorderMotionOf, recorderMoves } from '../src/CE_Application/utils/recorderMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => RECORDER_PRESETS.find((e) => e.slug === slug);
const recorder = (fields = {}) => {
  const control = createControl('Recorder');
  Object.assign(control._children.Recorder, fields);
  return control;
};

test('the catalogue: five groups in order, 18 presets under Recorder, each surviving its own file, after the Turing machine', () => {
  assert.deepEqual(RECORDER_PRESET_GROUPS.map((g) => g.id), ['attention', 'playback', 'record', 'take', 'demo']);
  assert.equal(RECORDER_PRESETS.length, 18);
  for (const entry of RECORDER_PRESETS) {
    assert.equal(entry.id, `ce:recorder:${entry.slug}`);
    assert.equal(entry.preset.category, 'Recorder');
    assert.equal(entry.type, 'Recorder');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Recorder');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Turing machine', 'after the Turing machine');
});

test('all but Attention are one setting of the Recorder section, none of it the take or what it plays', () => {
  for (const entry of RECORDER_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Recorder.'.length), v]));
    assert.ok(recorderMoves(recorderMotionOf(fields)), entry.slug);
    assert.ok(!['take', 'slots', 'state', 'playing', 'channel', 'seconds', 'bars', 'countIn', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it plays`);
  }
  for (const entry of RECORDER_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('record').preset.fields, { 'Recorder.demo': 'record' });
});

test('a preset file keeps only the words and switches the recorder knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Recorder.demo': 'loop' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Recorder.demo': 'play', 'Recorder.contour': 'yes' }).fields, { 'Recorder.demo': 'play' });
  assert.equal(read({ 'Recorder.take': { events: [] } }), null, 'its take is not a preset\'s to set');
  assert.equal(read({ 'Recorder.playing': false }), null, 'nor whether it plays');
});

test('refused with the reason: playing, a hand to arm it, the gutter, a count-in', () => {
  const refuses = (slug, fields) => recorderRefuses(byId(slug).preset, recorder(fields));
  for (const slug of ['note-flash', 'head-glow', 'note-thrown', 'row-light', 'loop-seam']) {
    assert.match(refuses(slug, { playing: false }), /set it Playing/, slug);
    assert.equal(refuses(slug, { playing: false, demo: 'play' }), '', `${slug}: its Demo plays`);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['rec-pulse', 'ink', 'layers']) {
    assert.match(refuses(slug, { editable: false }), /make it Editable/, slug);
    assert.equal(refuses(slug, { editable: false, demo: 'record' }), '', `${slug}: its Demo records`);
  }
  assert.match(refuses('row-light', { showGutter: false }), /show the Gutter/);
  assert.match(refuses('count-in'), /counts none in/);
  assert.equal(refuses('count-in', { countIn: 1 }), '');
  assert.equal(refuses('count-in', { demo: 'record' }), '', 'its Demo counts one in');
  for (const slug of ['velocity', 'contour', 'play', 'record', 'pulse']) {
    assert.equal(refuses(slug, { playing: false, editable: false, showGutter: false }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('note-flash').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a recorder wearing its preset, its own take empty', () => {
  assert.deepEqual(RECORDER_PANELS.map(([id]) => id), ['recorder-attention', 'recorder-playback', 'recorder-record', 'recorder-take', 'recorder-demo']);
  const sets = RECORDER_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of RECORDER_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('recorder-'.length);
    for (const entry of RECORDER_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const r = control._children.Recorder;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(r[path.slice('Recorder.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(recorderRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.deepEqual(r.take.events, [], `${entry.slug}: its own take empty, so nothing is played out`);
      if (group === 'attention') assert.equal(r.demo, 'off');
      else if (group === 'record') assert.equal(r.demo, 'record');
      else if (group !== 'demo') assert.equal(r.demo, 'play');
      worn += 1;
    }
  }
  assert.equal(worn, 18);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Recorder panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of RECORDER_PANELS) {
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
