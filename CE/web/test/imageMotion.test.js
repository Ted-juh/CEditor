// The Image's motion as numbers (utils/imageMotion.js; docs/design/component-presets.md, The Image), its
// presets and showcase (utils/imagePresets.js, scripts/componentPanels.js), and the still scenery it leaves
// while it moves.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  IMAGE_DEMOS, imageMotionOf, imageMoves, imageTilts, imageHasPicture, tiltFor, tiltStep, lookAt, demoPlays, tiltTransform,
  FLAT, TILT_DEG, LOOK_MS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/imageMotion.js';
import { IMAGE_PRESETS, IMAGE_PRESET_GROUPS } from '../src/CE_Application/utils/imagePresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, imageRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { isScenery } from '../src/CE_Application/utils/sceneryModel.js';
import { whyControlNotScenery } from '../src/CE_Application/utils/sceneryCompile.js';
import { IMAGE_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => IMAGE_PRESETS.find((e) => e.slug === slug);
const PICTURE = 'data:image/svg+xml,%3Csvg%20xmlns%3D%22http%3A%2F%2Fwww.w3.org%2F2000%2Fsvg%22%2F%3E';
const image = (fields = {}, src = PICTURE) => {
  const c = createControl('Image');
  c._children.Background._children.Fill.imageSrc = src;
  Object.assign(c._children.Image, fields);
  return c;
};

test('every setting is off by default; an Image has a section of its own for it, and a picture only with a source', () => {
  assert.deepEqual(IMAGE_DEMOS, ['off', 'look']);
  assert.equal(imageMoves(imageMotionOf(SECTION_DEFAULTS.Image)), false);
  assert.ok(createControl('Image')._children.Image, 'the section, on every new Image');
  assert.equal(imageHasPicture(createControl('Image')), false, 'a new Image has no picture yet');
  assert.equal(imageHasPicture(image()), true);
  assert.equal(imageTilts(imageMotionOf({ demo: 'look' })), true, 'the Demo tilts it, Tilt on or not');
  assert.equal(imageTilts(imageMotionOf({ sheen: true })), false);
});

test('the tilt: toward the hand, flat at the centre, at most the furthest it goes; it follows and arrives', () => {
  assert.deepEqual(tiltFor(0.5, 0.5), { rx: 0, ry: 0, gx: 0.5, gy: 0.5 });
  const right = tiltFor(1, 0.5);
  assert.equal(right.ry, TILT_DEG, 'the right edge comes toward a hand on the right');
  assert.equal(tiltFor(0.5, 0).rx, TILT_DEG, 'and the top toward one at the top');
  assert.equal(tiltFor(4, -3).ry, TILT_DEG, 'never past the edge');
  let at = { ...FLAT };
  for (let i = 0; i < 3; i += 1) at = tiltStep(at, right, 16);
  assert.ok(at.ry > 0 && at.ry < TILT_DEG);
  for (let i = 0; i < 80; i += 1) at = tiltStep(at, right, 16);
  assert.deepEqual(at, right, 'there, exactly');
  assert.equal(tiltTransform(FLAT), 'perspective(700px) rotateX(0.00deg) rotateY(0.00deg)');
});

test('Look around: a hand round an ellipse inside the picture, once every few seconds; a pointer holds it two seconds', () => {
  const path = Array.from({ length: 24 }, (_, i) => lookAt((i * LOOK_MS) / 24));
  assert.ok(path.every((p) => p.x > 0.1 && p.x < 0.9 && p.y > 0.1 && p.y < 0.9), 'inside');
  assert.ok(Math.abs(lookAt(0).x - lookAt(LOOK_MS).x) < 1e-9, 'round once');
  assert.ok(Math.abs(lookAt(0).y - 0.2) < 1e-9, 'from the top');
  assert.equal(demoPlays(1000, -1, true), false, 'not while a pointer is over it');
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});

test('an Image with motion is never folded into the still scenery; one at its defaults is', () => {
  assert.equal(isScenery(image()), true);
  for (const key of ['drift', 'sheen', 'tilt']) assert.equal(isScenery(image({ [key]: true })), false, key);
  assert.equal(isScenery(image({ demo: 'look' })), false);
  // And the ground's compiler treats one at rest as it always did: it does not draw a picture fill (and says
  // so), but the section alone is never the reason.
  assert.equal(whyControlNotScenery(image()), 'image or overlay fill');
  assert.equal(whyControlNotScenery(image({ sheen: true })), 'its Image section moves');
});

test('the catalogue: four groups, 11 presets under Image after the Scroll area; files keep its words and switches', () => {
  assert.deepEqual(IMAGE_PRESET_GROUPS.map((g) => g.id), ['attention', 'picture', 'light', 'demo']);
  assert.equal(IMAGE_PRESETS.length, 11);
  for (const entry of IMAGE_PRESETS) {
    assert.equal(entry.id, `ce:image:${entry.slug}`);
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, entry.slug);
    assert.ok(entry.what.length <= 60, entry.slug);
  }
  const at = COMPONENT_PRESETS.findIndex((c) => c.component === 'Scroll area');
  assert.deepEqual(COMPONENT_PRESETS.slice(at, at + 2).map((c) => c.component), ['Scroll area', 'Image']);
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'Image.demo': 'look', 'Image.tilt': true, 'Image.drift': 'on', 'Image.zoom': 2 }).fields, { 'Image.demo': 'look', 'Image.tilt': true });
});

test('refused with the reason: any of it on an Image with no picture; none of it on what has no Image section', () => {
  for (const entry of IMAGE_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.match(imageRefuses(entry.preset, image({}, '')), /has none: choose an image/, entry.slug);
    assert.equal(imageRefuses(entry.preset, image()), '', entry.slug);
  }
  for (const entry of IMAGE_PRESETS.filter((e) => e.group === 'attention')) assert.equal(imageRefuses(entry.preset, image({}, '')), '', entry.slug);
  assert.equal(applyPresetPatch(createControl('Label'), byId('drift').preset).patch, null, 'nor on a Label');
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('the showcase: four panels in four sets, every preset worn on a picture of its own, every caption legible', () => {
  const sets = IMAGE_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  let captions = 0;
  for (const [id, make] of IMAGE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('image-'.length);
    const pictures = new Set();
    for (const entry of IMAGE_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(control._children.Image[path.slice('Image.'.length)], value, entry.slug);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation}`);
      }
      assert.equal(imageRefuses(entry.preset, resolveControlForSet(control, set)), '', entry.slug);
      assert.ok(imageHasPicture(control), entry.slug);
      pictures.add(control._children.Background._children.Fill.imageSrc);
      worn += 1;
    }
    assert.equal(pictures.size, IMAGE_PRESETS.filter((e) => e.group === group).length, `${id}: a picture each`);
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
