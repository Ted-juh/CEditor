// The touch strip's presets and showcase panels (utils/stripPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Touch strip): the catalogue, what a file of one keeps, the
// refusals (what plays where a finger lands, on a wheel), and the five panels, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { STRIP_PRESETS, STRIP_PRESET_GROUPS } from '../src/CE_Application/utils/stripPresets.js';
import { WHEEL_PRESETS } from '../src/CE_Application/utils/wheelPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, wheelRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { STRIP_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { wheelMotionOf, wheelMoves } from '../src/CE_Application/utils/wheelMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => STRIP_PRESETS.find((e) => e.slug === slug);
const strip = (fields = {}) => {
  const control = createControl('Ribbon');
  Object.assign(control._children.Ribbon, { style: 'ribbon', ...fields });
  return control;
};

test('the catalogue: five groups in order, 15 presets under Touch strip, each surviving its own file, after the Panic', () => {
  assert.deepEqual(STRIP_PRESET_GROUPS.map((g) => g.id), ['attention', 'touch', 'light', 'readout', 'demo']);
  assert.equal(STRIP_PRESETS.length, 15);
  for (const entry of STRIP_PRESETS) {
    assert.equal(entry.id, `ce:strip:${entry.slug}`);
    assert.equal(entry.preset.category, 'Touch strip');
    assert.equal(entry.type, 'Ribbon');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Touch strip');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Panic', 'after the Panic');
});

test('all but Attention are settings of the Ribbon section; the light and readout ones are the wheels\' own, set alike', () => {
  for (const entry of STRIP_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Ribbon.'.length), v]));
    assert.ok(wheelMoves(wheelMotionOf(fields)), entry.slug);
    assert.ok(!['value', 'bipolar', 'returnToCenter', 'style', 'orientation', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it sends`);
  }
  for (const slug of ['bend-light', 'fill-rail', 'led-ladder', 'midi-value', 'values-thrown', 'sweep']) {
    assert.deepEqual(byId(slug).preset.fields, WHEEL_PRESETS.find((e) => e.slug === slug).preset.fields, `${slug}: as the wheels set it`);
  }
  assert.deepEqual(byId('tap').preset.fields, { 'Ribbon.demo': 'tap' });
});

test('a preset file keeps the strip\'s own words and switches', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Ribbon.demo': 'tap', 'Ribbon.touchRings': true, 'Ribbon.fingerTrail': 'yes' }).fields, { 'Ribbon.demo': 'tap', 'Ribbon.touchRings': true });
});

test('refused with the reason: what plays where a finger lands, on a wheel; the rest on the strip as the wheels have it', () => {
  const refuses = (slug, fields) => wheelRefuses(byId(slug).preset, strip(fields));
  for (const slug of ['touch-rings', 'trail', 'glow', 'tap']) {
    assert.match(refuses(slug, { style: 'wheel' }), /finger lands on a strip, and this is a wheel/, slug);
    assert.match(refuses(slug, { style: 'wheel3d' }), /choose the Ribbon style/, slug);
    assert.equal(refuses(slug), '', slug);
    assert.equal(refuses(slug, { style: 'strip' }), '', `${slug}: the sets' flat strip`);
  }
  for (const type of ['PitchWheel', 'ModWheel']) {
    const wheel = createControl(type);
    wheel._children.Ribbon.style = 'wheel';
    assert.match(wheelRefuses(byId('touch-rings').preset, wheel), /this is a wheel/, type);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('glow').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets that keep it a strip, each tile laid across and touched by a Demo', () => {
  assert.deepEqual(STRIP_PANELS.map(([id]) => id), ['strip-attention', 'strip-touch', 'strip-light', 'strip-readout', 'strip-demo']);
  const sets = STRIP_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of STRIP_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    assert.ok(!['wheel', 'wheel3d'].includes(set.families?.Ribbon?.component?.['Ribbon.style']), `${id}: ${set.id} keeps it a strip`);
    const group = id.slice('strip-'.length);
    for (const entry of STRIP_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const r = control._children.Ribbon;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(r[path.slice('Ribbon.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(wheelRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(r.orientation, 'horizontal');
      if (group === 'attention') assert.equal(r.demo, 'off');
      else assert.ok(['tap', 'sweep'].includes(r.demo), `${entry.slug}: touched by a Demo`);
      worn += 1;
    }
  }
  assert.equal(worn, 15);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Touch strip panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of STRIP_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 15 * 3, `${captions} captions`);
});
