// The Split Zone's presets and showcase panels (utils/splitZonePresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Split Zone): the catalogue, what a file of one keeps, the refusals,
// and the four panels, each tile a splitter wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { SPLIT_ZONE_PRESETS, SPLIT_ZONE_PRESET_GROUPS } from '../src/CE_Application/utils/splitZonePresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, splitZoneRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SPLIT_ZONE_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { splitMotionOf, splitMoves } from '../src/CE_Application/utils/splitZoneMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => SPLIT_ZONE_PRESETS.find((e) => e.slug === slug);
const splitter = (fields = {}) => {
  const control = createControl('SplitZone');
  Object.assign(control._children.SplitZone, fields);
  return control;
};
const zone = (lowNote, highNote, extra = {}) => ({ id: `z${lowNote}`, label: 'Z', lowNote, highNote, channel: 1, transpose: 0, enabled: true, ...extra });

test('the catalogue: four groups in order, 14 presets under SplitZone, each surviving its own file, after the Harmoniser', () => {
  assert.deepEqual(SPLIT_ZONE_PRESET_GROUPS.map((g) => g.id), ['attention', 'route', 'zones', 'demo']);
  assert.equal(SPLIT_ZONE_PRESETS.length, 14);
  for (const entry of SPLIT_ZONE_PRESETS) {
    assert.equal(entry.id, `ce:splitzone:${entry.slug}`);
    assert.equal(entry.preset.category, 'SplitZone');
    assert.equal(entry.type, 'SplitZone');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'SplitZone');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Harmoniser', 'after the Harmoniser');
});

test('all but Attention are one setting of the SplitZone section, none of it the zones or the routing', () => {
  for (const entry of SPLIT_ZONE_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('SplitZone.'.length), v]));
    assert.ok(splitMoves(splitMotionOf(fields)), entry.slug);
    assert.ok(!['zones', 'inputChannel', 'unmatched', 'passChannel', 'lowNote', 'highNote', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it routes`);
  }
  for (const entry of SPLIT_ZONE_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('split').preset.fields, { 'SplitZone.demo': 'split' });
});

test('a preset file keeps only the words and switches the splitter knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'SplitZone.demo': 'layer' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'SplitZone.demo': 'play', 'SplitZone.zoneTint': 'yes' }).fields, { 'SplitZone.demo': 'play' });
  assert.equal(read({ 'SplitZone.unmatched': 'pass' }), null, 'how it routes is not a preset\'s to set');
});

test('refused with the reason: a zone on, a zone that transposes, two zones that meet', () => {
  const refuses = (slug, fields) => splitZoneRefuses(byId(slug).preset, splitter(fields));
  for (const slug of ['lines', 'band-flash', 'channel-thrown', 'landing', 'tint', 'counts']) {
    assert.match(refuses(slug, { zones: [] }), /no zone here is on/, slug);
    assert.match(refuses(slug, { zones: [zone(36, 59, { enabled: false })] }), /no zone here is on/, `${slug}: one, off`);
    assert.equal(refuses(slug), '', slug);
  }
  assert.match(refuses('landing', { zones: [zone(36, 59), zone(60, 96)] }), /no zone here transposes/);
  for (const slug of ['edges', 'split']) {
    assert.match(refuses(slug, { zones: [zone(36, 55), zone(60, 96)] }), /no two zones here meet/, slug);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['play', 'pulse']) assert.equal(refuses(slug, { zones: [] }), '', `${slug}: plays as it is`);
  assert.equal(applyPresetPatch(createControl('Knob'), byId('tint').preset).patch, null, 'nor on a knob');
});

test('the showcase: four panels in four sets, each tile a splitter wearing its preset, played by a Demo, split at a note of its own', () => {
  assert.deepEqual(SPLIT_ZONE_PANELS.map(([id]) => id), ['splitzone-attention', 'splitzone-route', 'splitzone-zones', 'splitzone-demo']);
  const sets = SPLIT_ZONE_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  for (const [id, make] of SPLIT_ZONE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('splitzone-'.length);
    const splitAt = new Set();
    for (const entry of SPLIT_ZONE_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const z = control._children.SplitZone;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(z[path.slice('SplitZone.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(splitZoneRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      assert.equal(z.zones[0].highNote + 1, z.zones[1].lowNote, `${entry.slug}: its two zones meet`);
      if (group === 'attention') assert.equal(z.demo, 'off');
      else if (group !== 'demo') assert.equal(z.demo, 'play', `${entry.slug}: a Demo plays it`);
      splitAt.add(z.zones[0].highNote);
      worn += 1;
    }
    assert.equal(splitAt.size, SPLIT_ZONE_PRESETS.filter((e) => e.group === group).length, `${id}: no two split alike`);
  }
  assert.equal(worn, 14);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Split Zone panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of SPLIT_ZONE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 16 * 3, `${captions} captions`);
});
