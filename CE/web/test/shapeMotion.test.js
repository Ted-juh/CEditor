// The Shape's motion as numbers (utils/shapeMotion.js; docs/design/component-presets.md, The Shape), its
// presets and showcase (utils/shapePresets.js, scripts/componentPanels.js), and the still scenery it leaves
// while it moves.
import test from 'node:test';
import assert from 'node:assert/strict';

import { SHAPE_DEMOS, shapeMotionOf, shapeMoves, shapeHasOutline, morphKind, demoPlays, MORPH_MS, MORPH_KINDS, DEMO_RESUME_MS } from '../src/CE_Application/utils/shapeMotion.js';
import { SHAPE_PRESETS, SHAPE_PRESET_GROUPS } from '../src/CE_Application/utils/shapePresets.js';
import { SHAPE_KINDS } from '../src/CE_Application/utils/shapePrimitives.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, shapeRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { isScenery } from '../src/CE_Application/utils/sceneryModel.js';
import { SHAPE_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => SHAPE_PRESETS.find((e) => e.slug === slug);
const shape = (fields = {}) => { const c = createControl('Shape'); Object.assign(c._children.Shape, fields); return c; };

test('every setting is off by default; the Morph\'s kinds are real ones; a line has no outline', () => {
  assert.deepEqual(SHAPE_DEMOS, ['off', 'morph']);
  assert.equal(shapeMoves(shapeMotionOf(SECTION_DEFAULTS.Shape)), false);
  for (const kind of MORPH_KINDS) assert.ok(SHAPE_KINDS.includes(kind), kind);
  assert.equal(shapeHasOutline('line'), false);
  assert.equal(shapeHasOutline('star'), true);
});

test('Morph: from its own kind through the others and back; a write holds it two seconds', () => {
  assert.equal(morphKind(0, 'rectangle'), 'rectangle');
  assert.equal(morphKind(MORPH_MS + 1, 'rectangle'), MORPH_KINDS[0]);
  assert.equal(morphKind((MORPH_KINDS.length + 1) * MORPH_MS + 1, 'rectangle'), 'rectangle', 'back to its own');
  assert.equal(morphKind(MORPH_MS + 1, 'ellipse'), 'triangle', 'its own not twice');
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
});

test('a Shape with motion is never folded into the still scenery; one at its defaults is', () => {
  assert.equal(isScenery(shape()), true);
  for (const key of ['drawOn', 'spin', 'trace']) assert.equal(isScenery(shape({ [key]: true })), false, key);
  assert.equal(isScenery(shape({ demo: 'morph' })), false);
});

test('the catalogue: four groups, 12 presets under Shape after the Progress bar; files keep its words and switches', () => {
  assert.deepEqual(SHAPE_PRESET_GROUPS.map((g) => g.id), ['attention', 'line', 'body', 'demo']);
  assert.equal(SHAPE_PRESETS.length, 12);
  for (const entry of SHAPE_PRESETS) {
    assert.equal(entry.id, `ce:shape:${entry.slug}`);
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, entry.slug);
    assert.ok(entry.what.length <= 60, entry.slug);
  }
  const at = COMPONENT_PRESETS.findIndex((c) => c.component === 'Progress bar');
  assert.deepEqual(COMPONENT_PRESETS.slice(at, at + 2).map((c) => c.component), ['Progress bar', 'Shape']);
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Shape.demo': 'morph', 'Shape.spin': true, 'Shape.glow': 1, 'Shape.kind': 'star' }).fields, { 'Shape.demo': 'morph', 'Shape.spin': true });
});

test('refused with the reason: what plays about an outline, on a line', () => {
  for (const slug of ['ripple', 'glow', 'morph']) {
    assert.match(shapeRefuses(byId(slug).preset, shape({ kind: 'line' })), /a line has none: choose another Kind/, slug);
    assert.equal(shapeRefuses(byId(slug).preset, shape()), '', slug);
  }
  for (const slug of ['draw-on', 'march', 'trace', 'spin']) assert.equal(shapeRefuses(byId(slug).preset, shape({ kind: 'line' })), '', `${slug} on a line`);
  assert.equal(applyPresetPatch(createControl('Label'), byId('spin').preset).patch, null, 'nor on a Label');
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('the showcase: four panels in four sets, every preset worn, every caption legible', () => {
  const sets = SHAPE_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  let captions = 0;
  for (const [id, make] of SHAPE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('shape-'.length);
    for (const entry of SHAPE_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(control._children.Shape[path.slice('Shape.'.length)], value, entry.slug);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation}`);
      }
      assert.equal(shapeRefuses(entry.preset, resolveControlForSet(control, set)), '', entry.slug);
      worn += 1;
    }
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}`);
      captions += 1;
    }
  }
  assert.equal(worn, 12);
  assert.equal(captions, 12 * 3 + 2 * 4);
});
