// The Group's and the Container's motion as numbers (utils/frameMotion.js; docs/design/component-presets.md,
// The Group and the Container), their presets and showcase (utils/framePresets.js, scripts/componentPanels.js).
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  FRAME_DEMOS, frameMotionOf, frameMoves, bracketArm, bracketPaths, cascadeDelay, readingOrder, litAt, spotIndex, demoPlays,
  BRACKET_MIN, BRACKET_MAX, CASCADE_DELAY_MS, CASCADE_STEP_MS, LIT_FADE_MS, SPOT_MS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/frameMotion.js';
import { FRAME_PRESETS, FRAME_PRESET_GROUPS } from '../src/CE_Application/utils/framePresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, frameRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { FRAME_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { getChildControls } from '../src/CE_Application/utils/containment.js';
import { whyControlNotScenery } from '../src/CE_Application/utils/sceneryCompile.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => FRAME_PRESETS.find((e) => e.slug === slug);
const frame = (type = 'Group', holds = true) => {
  const c = createControl(type);
  if (holds) {
    const child = createControl('Knob');
    child._children.Core.id = 'kid';
    c._children.Children._children = { kid: child };
  }
  return c;
};

test('every setting is off by default; a Group and a Container both carry the section', () => {
  assert.deepEqual(FRAME_DEMOS, ['off', 'spotlight']);
  assert.equal(frameMoves(frameMotionOf(SECTION_DEFAULTS.Frame)), false);
  assert.ok(createControl('Group')._children.Frame && createControl('Container')._children.Frame);
  assert.equal(createControl('TabContainer')._children.Frame, undefined, 'not a tab container: it has its own');
  assert.equal(frameMotionOf({ demo: 'tour' }).demo, 'off');
  // The ground's compiler draws an empty Container at rest as it always did, and not one whose frame moves.
  const still = createControl('Container');
  assert.equal(whyControlNotScenery(still), null);
  still._children.Frame.trace = true;
  assert.equal(whyControlNotScenery(still), 'its Frame section moves');
});

test('the brackets: an L at each corner, arms a fraction of the shorter side, within bounds', () => {
  assert.equal(bracketArm(220, 100), 100 * 0.18);
  assert.equal(bracketArm(30, 30), BRACKET_MIN);
  assert.equal(bracketArm(900, 600), BRACKET_MAX);
  const paths = bracketPaths(220, 130);
  assert.equal(paths.length, 4);
  assert.equal(paths[0], 'M 3 25 V 3 H 25', 'top left, inset 3, arms at their longest');
  assert.match(paths[2], /^M 217 [\d.]+ V 127 H [\d.]+$/, 'bottom right');
});

test('the cascade: in reading order, one after another', () => {
  assert.equal(cascadeDelay(0), CASCADE_DELAY_MS);
  assert.equal(cascadeDelay(3), CASCADE_DELAY_MS + 3 * CASCADE_STEP_MS);
  // A button below a row of three knobs, given out of order: the row left to right, then the button.
  const boxes = [{ x: 20, y: 90 }, { x: 150, y: 30 }, { x: 20, y: 31 }, { x: 85, y: 29 }];
  assert.deepEqual(readingOrder(boxes), [2, 3, 1, 0]);
});

test('lit while a hand is in it, fading after; the Spotlight round each in turn; a hand holds it two seconds', () => {
  assert.equal(litAt(true, 9999), 1);
  assert.equal(litAt(false, -1), 0, 'never touched');
  assert.equal(litAt(false, LIT_FADE_MS / 2), 0.5);
  assert.equal(litAt(false, LIT_FADE_MS), 0);
  assert.equal(spotIndex(0, 4), 0);
  assert.equal(spotIndex(SPOT_MS + 1, 4), 1);
  assert.equal(spotIndex(4 * SPOT_MS + 1, 4), 0, 'round again');
  assert.equal(demoPlays(1000, -1, true), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});

test('the catalogue: four groups, 11 presets under Group and Container after the Image; files keep its words and switches', () => {
  assert.deepEqual(FRAME_PRESET_GROUPS.map((g) => g.id), ['attention', 'frame', 'inside', 'demo']);
  assert.equal(FRAME_PRESETS.length, 11);
  for (const entry of FRAME_PRESETS) {
    assert.equal(entry.id, `ce:group:${entry.slug}`);
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, entry.slug);
    assert.ok(entry.what.length <= 60, entry.slug);
    assert.equal(applyPresetPatch(frame('Container'), entry.preset).reason, undefined, `${entry.slug}: fits a Container too`);
  }
  const at = COMPONENT_PRESETS.findIndex((c) => c.component === 'Image');
  assert.deepEqual(COMPONENT_PRESETS.slice(at, at + 2).map((c) => c.component), ['Image', 'Group and Container']);
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Frame.demo': 'spotlight', 'Frame.trace': true, 'Frame.glow': 1, 'Frame.accentColour': 'FFFF0000' }).fields, { 'Frame.demo': 'spotlight', 'Frame.trace': true },
    'a preset keeps the frame\'s colours: its accent is the set\'s or the author\'s');
});

test('refused with the reason: what plays on what it holds, on one that holds nothing', () => {
  for (const type of ['Group', 'Container']) {
    for (const slug of ['cascade', 'spotlight']) {
      assert.match(frameRefuses(byId(slug).preset, frame(type, false)), /holds nothing: put controls in it/, `${type} ${slug}`);
      assert.equal(frameRefuses(byId(slug).preset, frame(type)), '', `${type} ${slug}`);
    }
    for (const slug of ['trace', 'brackets', 'glow', 'lit']) assert.equal(frameRefuses(byId(slug).preset, frame(type, false)), '', `${type} ${slug}`);
  }
  assert.equal(applyPresetPatch(createControl('Label'), byId('trace').preset).patch, null, 'nor on a Label');
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('the showcase: four panels in four sets, Containers on Frame\'s and Groups on the rest, each a section of controls, nothing bound', () => {
  const sets = FRAME_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  let captions = 0;
  for (const [id, make] of FRAME_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('group-'.length);
    for (const entry of FRAME_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      assert.equal(control._children.Core.controlType, group === 'frame' ? 'Container' : 'Group', entry.slug);
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(control._children.Frame[path.slice('Frame.'.length)], value, entry.slug);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation}`);
      }
      assert.equal(frameRefuses(entry.preset, resolveControlForSet(control, set)), '', entry.slug);
      const kids = getChildControls(control);
      assert.deepEqual(kids.map((k) => k._children.Core.controlType).sort(), ['Button', 'Knob', 'Knob', 'Knob'], entry.slug);
      assert.ok(kids.every((k) => !(k._children.DeviceBindings?.bindings ?? []).length), `${entry.slug}: nothing bound`);
      worn += 1;
    }
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}`);
      captions += 1;
    }
  }
  assert.equal(worn, 11);
  assert.equal(captions, 11 * 3 + 2 * 4);
});
