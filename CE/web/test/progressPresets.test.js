// The Progress bar's presets and showcase panels (utils/progressPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Progress bar): the catalogue, what a file of one keeps, the
// refusals (a set drawing the bar as a device; the percentage on a bar that stands up; a Demo on a bar fed
// by a control), and the four panels.
import test from 'node:test';
import assert from 'node:assert/strict';

import { PROGRESS_PRESETS, PROGRESS_PRESET_GROUPS } from '../src/CE_Application/utils/progressPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, progressRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { PROGRESS_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { meterDeviceDrawn } from '../src/CE_Application/models/meterDeviceParts.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => PROGRESS_PRESETS.find((e) => e.slug === slug);
const bar = (meter = {}) => { const c = createControl('ProgressBar'); Object.assign(c._children.Meter, meter); return c; };

test('the catalogue: four groups in order, 12 presets under Progress bar, each surviving its own file, after the Range', () => {
  assert.deepEqual(PROGRESS_PRESET_GROUPS.map((g) => g.id), ['attention', 'fill', 'done', 'demo']);
  assert.equal(PROGRESS_PRESETS.length, 12);
  for (const entry of PROGRESS_PRESETS) {
    assert.equal(entry.id, `ce:progress:${entry.slug}`);
    assert.equal(entry.preset.category, 'Progress bar');
    assert.equal(entry.type, 'ProgressBar');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, entry.slug);
    assert.ok(entry.what.length <= 60, entry.slug);
    if (entry.group !== 'attention') assert.ok(Object.keys(entry.preset.fields).every((k) => k.startsWith('Progress.')), entry.slug);
  }
  const at = COMPONENT_PRESETS.findIndex((c) => c.component === 'Range');
  assert.deepEqual(COMPONENT_PRESETS.slice(at, at + 2).map((c) => c.component), ['Range', 'Progress bar']);
});

test('a preset file keeps the bar\'s own words and switches', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Progress.demo': 'stages', 'Progress.stripes': true, 'Progress.percent': 'yes' }).fields, { 'Progress.demo': 'stages', 'Progress.stripes': true });
});

test('refused with the reason: on a bar a set draws as a device; the percentage standing up; a Demo fed by a control', () => {
  const device = resolveControlForSet(bar(), getControlSet('eurorack'));
  assert.ok(meterDeviceDrawn(device), 'Eurorack draws it as a device');
  for (const slug of ['stripes', 'shimmer', 'done-flash', 'marks', 'percent']) {
    assert.match(progressRefuses(byId(slug).preset, device), /draws the bar as a device: choose Original parts/, slug);
    const original = structuredClone(device);
    original._children.Core.controlForm = 'original';
    assert.equal(progressRefuses(byId(slug).preset, original), '', `${slug}: its Original parts`);
  }
  assert.equal(progressRefuses(byId('load').preset, device), '', 'a Demo is a level: any drawing shows it');
  assert.match(progressRefuses(byId('percent').preset, bar({ orientation: 'vertical' })), /stands up: set the Orientation to Horizontal/);
  assert.match(progressRefuses(byId('load').preset, bar({ valueSourceId: 'k1' })), /shows a control's value: clear its Source/);
  assert.equal(applyPresetPatch(createControl('Meter'), byId('stripes').preset).patch, null, 'nor on a Meter');
});

test('the showcase: four panels in four sets, in their Original parts, filled by a Demo everywhere but Attention', () => {
  assert.deepEqual(PROGRESS_PANELS.map(([id]) => id), ['progress-attention', 'progress-fill', 'progress-done', 'progress-demo']);
  const sets = PROGRESS_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of PROGRESS_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('progress-'.length);
    for (const entry of PROGRESS_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      assert.equal(control._children.Core.controlForm, 'original');
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(control._children.Progress[path.slice('Progress.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(progressRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(control._children.Progress.demo !== 'off', group !== 'attention', entry.slug);
      worn += 1;
    }
  }
  assert.equal(worn, 12);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Progress bar panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of PROGRESS_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground}`);
      captions += 1;
    }
  }
  assert.equal(captions, 12 * 3 + 2 * 4);
});
