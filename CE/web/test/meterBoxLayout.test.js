// A meter drawn with its parts, laid out in its own box (utils/meterBoxLayout.js): a bar meter
// stretched along its reading and turned to its Orientation, a picture cut to what it draws, a new
// picture inserted at its own shape, and the control's colour frames on the part that stands for it
// (utils/partsBody.js). Found 2026-12-09: a new panel's meter drew a 49 by 10 bar in its 220 by 34 box.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { getControlSet, OFFERED_CONTROL_SETS } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { meterDeviceDrawn } from '../src/CE_Application/models/meterDeviceParts.js';
import { meterFormFamily } from '../src/CE_Application/models/meterFormParts.js';
import { meterBoxPlan, meterLaidOut, meterPartsInPlan, meterPictureSize, meterValueAxis } from '../src/CE_Application/utils/meterBoxLayout.js';
import { renderedLookJobs, renderedMeterPartSpec } from '../src/CE_Application/utils/renderedLookCore.js';
import { meterPartBox, meterPartDrawing } from '../src/CE_Application/utils/meterParts.js';
import { meterDeviceLayers } from '../src/CE_Application/utils/valueControlLayers.js';
import { bodyPartOf } from '../src/CE_Application/utils/partsBody.js';
import { controlColoursOnBody } from '../src/CE_Application/utils/keyframeAnimation.js';

const source = (path) => readFileSync(new URL(`../src/CE_Application/${path}`, import.meta.url), 'utf8');
const close = (actual, expected, message, within = 0.01) => assert.ok(Math.abs(actual - expected) <= within, `${message}: ${actual} is not ${expected}`);

// A meter drawn with one of the forms as parts, as a set that gives it that form draws it.
function formMeter(form, type = 'Meter', edit = null) {
  const family = meterFormFamily(type, form, { face: 'FFDEDBD2' });
  const control = createControl(type);
  edit?.(control._children);
  return resolveControlForSet(control, { ...getControlSet('graphite'), id: `test-${form}`, families: { [type]: family } });
}
const partsOf = (control) => control._children.Parts._children;
// The box a part is drawn in, in the box's pixels.
function drawnBox(plan, laid, name) {
  const box = meterPartBox(laid[name], plan.frame);
  const s = plan.scale;
  return { x: box.x * s, y: box.y * s, w: box.w * s, h: box.h * s };
}
// What a drawing covers, from the corners of its outlines (a plain fill draws one as M x y L ... Z).
function covered(drawing) {
  const numbers = drawing.paths.flatMap((path) => path.d.match(/-?[\d.]+/g).map(Number));
  const xs = numbers.filter((_, i) => i % 2 === 0);
  const ys = numbers.filter((_, i) => i % 2 === 1);
  return { x: Math.min(...xs), y: Math.min(...ys), w: Math.max(...xs) - Math.min(...xs), h: Math.max(...ys) - Math.min(...ys) };
}

test('which way a meter shows its reading: along, up, or a picture', () => {
  assert.equal(meterValueAxis(partsOf(formMeter('bar'))), 'x');
  assert.equal(meterValueAxis(partsOf(formMeter('ruler'))), 'x', 'a cursor sliding along');
  assert.equal(meterValueAxis(partsOf(formMeter('dots'))), 'x', 'a row of lamps lit from the left');
  assert.equal(meterValueAxis(partsOf(formMeter('column'))), 'y', 'a glass filling from its foot');
  for (const form of ['vu', 'dial', 'radio', 'counter']) assert.equal(meterValueAxis(partsOf(formMeter(form))), null, form);
  assert.equal(meterValueAxis(partsOf(createControl('Meter'))), null, 'nothing drawn');
});

test('a bar fills its box: the frame takes the box\'s proportions, the bar its whole length and height', () => {
  const meter = formMeter('bar');
  const plan = meterBoxPlan(partsOf(meter), 220, 34);
  close(plan.frame.width / plan.frame.height, 220 / 34, 'the frame is the box\'s shape');
  const laid = meterPartsInPlan(plan, partsOf(meter));
  const groove = drawnBox(plan, laid, 'track');
  close(groove.x, 0, 'from the left edge', 0.05);
  close(groove.w, 220, 'to the right', 0.05);
  close(groove.h, 34, 'the box\'s height', 0.05);
  // Before: the 160 by 100 frame met the box at 0.34, and the groove was 144 by 30 of it.
  assert.ok(groove.w > 4 * 144 * 0.34, 'four times what it was');
  // The fill grows from the left across the whole groove.
  const full = covered(meterPartDrawing('indicator', laid.indicator, { p: 1, frame: plan.frame }));
  close(full.w, plan.frame.width, 'a full fill spans the frame', 0.05);
  // A progress bar's 220 by 20 the same.
  const bar = formMeter('bar', 'ProgressBar');
  const barPlan = meterBoxPlan(partsOf(bar), 220, 20);
  close(drawnBox(barPlan, meterPartsInPlan(barPlan, partsOf(bar)), 'indicator').w, 220, 'the progress bar\'s fill', 0.05);
});

test('Vertical stands a bar up: turned, it fills from its foot, and its box is the tall one', () => {
  const meter = formMeter('bar', 'Meter', (k) => { k.Meter.orientation = 'vertical'; });
  const plan = meterBoxPlan(partsOf(meter), 34, 200, { orientation: 'vertical' });
  assert.equal(plan.axis, 'y');
  assert.equal(plan.turned, true);
  close(plan.frame.height / plan.frame.width, 200 / 34, 'the frame is the box\'s shape');
  const laid = meterPartsInPlan(plan, partsOf(meter));
  assert.equal(laid.indicator.fillFrom, 'bottom');
  const half = covered(meterPartDrawing('indicator', laid.indicator, { p: 0.5, frame: plan.frame }));
  const groove = meterPartBox(laid.track, plan.frame);
  close(half.y + half.h, groove.y + groove.h, 'a half fill stands on the groove\'s foot', 0.05);
  close(half.h, groove.h / 2, 'and reaches half way up', 0.05);
  // A column, drawn standing, lies down in a horizontal meter: it fills from the left.
  const column = formMeter('column');
  const lying = meterBoxPlan(partsOf(column), 220, 34);
  assert.equal(lying.turned, true);
  assert.equal(meterPartsInPlan(lying, partsOf(column)).indicator.fillFrom, 'left');
  // An Arc, a plain meter's, runs along as Horizontal does.
  assert.equal(meterBoxPlan(partsOf(meter), 220, 34, { orientation: 'arc' }).axis, 'x');
});

test('only the run of the reading stretches: a cursor ends where its scale ends, a small part keeps its size', () => {
  const ruler = formMeter('ruler');
  const plan = meterBoxPlan(partsOf(ruler), 400, 40);
  const laid = meterPartsInPlan(plan, partsOf(ruler));
  const scale = meterPartBox(laid.scale, plan.frame);
  const start = meterPartDrawing('indicator', laid.indicator, { p: 0, frame: plan.frame });
  const end = meterPartDrawing('indicator', laid.indicator, { p: 1, frame: plan.frame });
  const centre = (drawing) => drawing.box.x + drawing.box.w / 2 + Number(/translate\(([-\d.]+)/.exec(drawing.transform)?.[1] ?? 0);
  close(centre(start), scale.x, 'the cursor starts on the first tick', 0.1);
  close(centre(end), scale.x + scale.w, 'and ends on the last', 0.1);
  // The cursor's head is as wide as it was drawn; the ruler's line runs most of the length and grows.
  close(meterPartBox(laid.marker, plan.frame).w, 14, 'the head keeps its 14 units');
  assert.ok(meterPartBox(laid.track, plan.frame).w > 144 * 1.5, 'the line grows with the box');
  // What lies past the run keeps its size: the line overhangs the scale by 2 units either side.
  close(scale.x - meterPartBox(laid.track, plan.frame).x, 2, 'the overhang', 0.05);
});

test('a box too short for the drawing fits it whole, never squeezing it', () => {
  const meter = formMeter('bar');
  const plan = meterBoxPlan(partsOf(meter), 60, 60);
  const laid = meterPartsInPlan(plan, partsOf(meter));
  const groove = meterPartBox(laid.track, plan.frame);
  close(groove.w / groove.h, 144 / 30, 'the groove keeps its proportions');
  close(groove.w * plan.scale, 60, 'across the box\'s width', 0.05);
  close(groove.y * plan.scale + (groove.h * plan.scale) / 2, 30, 'centred down it', 0.05);
});

test('a turned part keeps its look: a pointer points at its scale, a sheen turns with the bar, a shadow stays below', () => {
  const ruler = formMeter('ruler');
  const plan = meterBoxPlan(partsOf(ruler), 40, 300, { orientation: 'vertical' });
  const laid = meterPartsInPlan(plan, partsOf(ruler));
  assert.equal(laid.marker.shape, 'path');
  // Drawn pointing down, its tip at the foot's middle; turned, at the left side's middle.
  const tip = laid.marker.shapePath.match(/[-\d.]+/g).map(Number);
  const points = [];
  for (let i = 0; i + 1 < tip.length; i += 2) points.push([tip[i], tip[i + 1]]);
  assert.ok(points.some(([x, y]) => Math.abs(x) < 1e-6 && Math.abs(y - 0.5) < 1e-6), `a point at (0, 0.5): ${laid.marker.shapePath}`);
  // The capsule's sheen ran top to bottom (180); turned, it runs right to left (270).
  const capsule = formMeter('capsule');
  const standing = meterPartsInPlan(meterBoxPlan(partsOf(capsule), 40, 300, { orientation: 'vertical' }), partsOf(capsule));
  assert.equal(standing.cover._children.Background._children.Fill.gradient.angle, 270);
  // A drop shadow is the same size in the drawing's units, whatever the frame.
  const shadowed = formMeter('bar', 'Meter', (k) => Object.assign(k.Parts._children.track, { shadowOffset: 5, shadowBlur: 2 }));
  const shadowPlan = meterBoxPlan(partsOf(shadowed), 220, 34);
  const track = meterPartsInPlan(shadowPlan, partsOf(shadowed)).track;
  close((track.shadowOffset / 100) * shadowPlan.frame.height, 5, 'five units down');
});

test('round lamps stay round: a row that stretches holds more of them; square lamps widen', () => {
  const dots = formMeter('dots');
  const plan = meterBoxPlan(partsOf(dots), 400, 40);
  const laid = meterPartsInPlan(plan, partsOf(dots));
  assert.ok(laid.indicator.patternCount > 15, `more columns: ${laid.indicator.patternCount}`);
  assert.equal(laid.indicator.patternRows, 4, 'as many rows');
  const blocks = formMeter('blocks');
  const blockPlan = meterBoxPlan(partsOf(blocks), 400, 40);
  assert.equal(meterPartsInPlan(blockPlan, partsOf(blocks)).indicator.patternCount, 8, 'eight blocks, wider');
});

test('a picture is cut to what it draws and fitted whole; a new one lands in a box of its shape', () => {
  const vu = formMeter('vu');
  const plan = meterBoxPlan(partsOf(vu), 148, 74);
  assert.equal(plan.picture, true);
  assert.equal(plan.axis, null);
  // The VU's case: 148 by 74 of the frame, from (6, 13).
  close(plan.frame.width, 149, 'its case and its edge', 0.6);
  close(plan.frame.height, 75, 'its case and its edge', 0.6);
  const laid = meterPartsInPlan(plan, partsOf(vu));
  close(meterPartBox(laid.housing, plan.frame).x, 0.5, 'the case at the frame\'s edge, its border inside it', 0.05);
  assert.deepEqual(meterPictureSize(partsOf(vu)), { width: 149, height: 75 });
  assert.equal(meterPictureSize(partsOf(formMeter('bar'))), null, 'a bar lays itself out in any box');
  // A needle swinging and an arc of ticks stay inside the case: the counter and the dial likewise.
  for (const form of ['dial', 'radio', 'counter']) {
    const size = meterPictureSize(partsOf(formMeter(form)));
    assert.ok(size.width <= 160 && size.height <= 100 && size.width > 100 && size.height > 50, `${form}: ${JSON.stringify(size)}`);
  }
  // The insert asks the panel's set for the picture's shape (stores/controls.js addControl).
  assert.match(source('stores/controls.js'), /const picture = pictureInsertSize\(control, panel\);/);
});

test('every offered set: a bar meter fills a 220 by 34 box, a picture keeps its shape', () => {
  let bars = 0;
  for (const set of OFFERED_CONTROL_SETS) {
    const meter = resolveControlForSet(createControl('Meter'), getControlSet(set.id));
    if (!meterDeviceDrawn(meter)) continue;
    const parts = partsOf(meter);
    const plan = meterBoxPlan(parts, 220, 34);
    assert.ok(plan, `${set.id}: laid out`);
    if (plan.picture) continue;
    bars += 1;
    close(plan.frame.width * plan.scale, 220, `${set.id}: the whole width`, 0.05);
    close(plan.frame.height * plan.scale, 34, `${set.id}: the whole height`, 0.05);
  }
  assert.ok(bars >= 35, `most sets draw a bar: ${bars}`);
});

test('the layer export lays a bar meter out as the panel does', () => {
  const meter = formMeter('bar');
  let n = 0;
  const built = meterDeviceLayers({ resolved: meter, rect: { x: 0, y: 0, width: 220, height: 34 }, channel: 'v', prefix: 'm', zIndex: 0, uniqueName: (name) => `${name}${n++}` });
  const track = built.parts.find((part) => (built.partNames.track ?? []).includes(part.name));
  const layout = track._children.Layout;
  close(layout.width, 220, 'the groove across the box', 0.05);
  close(layout.height, 34, 'and down it', 0.05);
  assert.match(source('utils/valueControlLayers.js'), /const lay = meterBoxPlan\(designed, width, height, \{ orientation: meter\.orientation \}\);/);
  assert.match(source('editor/ControlAnatomy.svelte'), /meterBoxPlan\(meterParts, width, height, \{ orientation: cfg\.orientation \}\)/);
});

test('a rendered housing is baked laid out, as the panel asks for it', () => {
  // Ember's ladder in its housing, the housing rendered, in a new panel's 220 by 34.
  const meter = resolveControlForSet(createControl('Meter'), getControlSet('ember'));
  const parts = partsOf(meter);
  parts.housing.look = 'rendered';
  const plan = meterBoxPlan(parts, 220, 34);
  const asked = renderedMeterPartSpec(meterPartsInPlan(plan, parts).housing, {
    colour: parts.housing._children.Background._children.Fill.colour, topColour: null, lamp: null, name: 'housing', frame: plan.frame,
  });
  const baked = renderedLookJobs(meter, { layMeter: meterLaidOut }).map((job) => job.spec);
  assert.deepEqual(baked, [asked], 'the image the bake makes is the one the housing asks for');
  // Designed in the 160 by 100 frame, it was another block: the bake has to lay it out to find it.
  const designed = renderedLookJobs(meter).map((job) => job.spec);
  assert.notDeepEqual(designed, baked);
  // Both bakes lay it out: the editor's and the export tools'.
  assert.match(source('utils/renderedLook.js'), /renderedLookJobs\(drawn, \{ lamp, resolveColour, layMeter: meterLaidOut \}\)/);
  assert.match(readFileSync(new URL('../../../tools/scripts/lib/bakeRenderedLooks.mjs', import.meta.url), 'utf8'), /layMeter: meterLaidOut/);
});

test('Graphite Studio, the set new panels start on, draws its meters plain; other sets keep their forms', () => {
  for (const type of ['Meter', 'ProgressBar']) {
    assert.equal(meterDeviceDrawn(resolveControlForSet(createControl(type), getControlSet('graphite-studio'))), false, type);
    assert.equal(meterDeviceDrawn(resolveControlForSet(createControl(type), getControlSet('ember'))), true, `${type} in Ember`);
  }
});

test('a colour frame on a control drawn with its parts paints the part that stands for it', () => {
  assert.equal(bodyPartOf(resolveControlForSet(createControl('Meter'), getControlSet('console'))), 'housing', 'a needle meter\'s case');
  assert.equal(bodyPartOf(formMeter('bar')), 'track', 'a bar\'s groove');
  assert.equal(bodyPartOf(resolveControlForSet(createControl('Button'), getControlSet('console'))), 'key', 'a key');
  assert.equal(bodyPartOf(resolveControlForSet(createControl('Meter'), getControlSet('graphite-studio'))), '', 'a plain meter paints its own face');
  assert.equal(bodyPartOf(createControl('Label')), '');
  const colours = new Map([['', { paint: ['a-paint'], shape: ['a-shape'], stroke: ['a-stroke'], text: [] }], ['housing', { shape: ['own'] }]]);
  const moved = controlColoursOnBody(colours, 'housing');
  assert.deepEqual(moved.get('housing').shape, ['a-shape', 'own'], 'the control\'s first, the part\'s own over it');
  assert.deepEqual(moved.get(''), colours.get(''), 'the control keeps its own');
  assert.equal(controlColoursOnBody(colours, ''), colours, 'no body, nothing moved');
  assert.match(source('editor/CanvasControl.svelte'), /partColours=\{anatomyColours\}/);
  assert.match(source('components/AnimationTab.svelte'), /data-fill-body=\{fillBody\}/);
});
