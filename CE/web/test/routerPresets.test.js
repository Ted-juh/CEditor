// The Router's presets and showcase panels (utils/routerPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Router): the catalogue, what a file of one keeps, the refusals,
// and the five panels, each tile a router wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { ROUTER_PRESETS, ROUTER_PRESET_GROUPS } from '../src/CE_Application/utils/routerPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, routerRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { ROUTER_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { routerMotionOf, routerMoves } from '../src/CE_Application/utils/routerMotion.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => ROUTER_PRESETS.find((e) => e.slug === slug);
const router = (fields = {}) => {
  const control = createControl('Router');
  Object.assign(control._children.Router, fields);
  return control;
};

test('the catalogue: five groups in order, 16 presets under Router, each surviving its own file, after the Timbre', () => {
  assert.deepEqual(ROUTER_PRESET_GROUPS.map((g) => g.id), ['attention', 'input', 'curve', 'lanes', 'demo']);
  assert.equal(ROUTER_PRESETS.length, 16);
  for (const entry of ROUTER_PRESETS) {
    assert.equal(entry.id, `ce:router:${entry.slug}`);
    assert.equal(entry.preset.category, 'Router');
    assert.equal(entry.type, 'Router');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  const at = COMPONENT_PRESETS.findIndex((e) => e.component === 'Router');
  assert.equal(COMPONENT_PRESETS[at - 1].component, 'Timbre', 'after the Timbre');
});

test('all but Attention are one setting of the Router section, none of it the curve, the source or the lanes', () => {
  for (const entry of ROUTER_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Router.'.length), v]));
    assert.ok(routerMoves(routerMotionOf(fields)), entry.slug);
    assert.ok(!['curve', 'destinations', 'source', 'invert', 'deadzone', 'testInput', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it sends`);
  }
  for (const entry of ROUTER_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('breath').preset.fields, { 'Router.demo': 'breath' });
});

test('a preset file keeps only the words and switches the router knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Router.demo': 'wobble' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Router.demo': 'sweep', 'Router.peakHold': 'yes' }).fields, { 'Router.demo': 'sweep' });
  assert.equal(read({ 'Router.deadzone': 0.2 }), null, 'how it shapes is not a preset\'s to set');
});

test('refused with the reason: a curve to light, a node between its ends, a destination to draw on', () => {
  const refuses = (slug, fields) => routerRefuses(byId(slug).preset, router(fields));
  assert.match(refuses('light', { curve: [] }), /has none: add a point/);
  assert.equal(refuses('light'), '');
  assert.match(refuses('node-flash', { curve: [{ id: 'a', x: 0, y: 0 }, { id: 'b', x: 1, y: 1 }] }), /none between its ends/);
  assert.equal(refuses('node-flash'), '');
  for (const slug of ['wires', 'peak-hold', 'glow']) {
    assert.match(refuses(slug, { destinations: [] }), /sends to none/, slug);
    assert.match(refuses(slug, { destinations: [{ id: 'r0', label: 'X', enabled: false }] }), /enable one/, `${slug}: none enabled`);
    assert.equal(refuses(slug), '', slug);
  }
  for (const slug of ['history', 'lamp', 'value', 'trace', 'sweep', 'breath', 'pulse']) {
    assert.equal(refuses(slug, { curve: [], destinations: [], editable: false }), '', `${slug}: plays as it is`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('lamp').preset).patch, null, 'nor on a knob');
});

test('the showcase: five panels in five sets, each tile a router wearing its preset, its input swept from a value of its own', () => {
  assert.deepEqual(ROUTER_PANELS.map(([id]) => id), ['router-attention', 'router-input', 'router-curve', 'router-lanes', 'router-demo']);
  const sets = ROUTER_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 5, sets.join(', '));
  let worn = 0;
  for (const [id, make] of ROUTER_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('router-'.length);
    const starts = new Set();
    for (const entry of ROUTER_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const r = control._children.Router;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(r[path.slice('Router.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(routerRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      if (group === 'attention') assert.equal(r.demo, 'off');
      else if (group !== 'demo') assert.equal(r.demo, 'sweep', `${entry.slug}: a Demo sweeps its input`);
      starts.add(r.testInput);
      worn += 1;
    }
    assert.equal(starts.size, ROUTER_PRESETS.filter((e) => e.group === group).length, `${id}: no two start alike`);
  }
  assert.equal(worn, 16);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Router panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of ROUTER_PANELS) {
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
