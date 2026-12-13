// The crossfader's handle styles become its own parts (docs/design/changeable-control-sets.md,
// piece B), as the knob, button, switch and meter forms did. Its parts are laid along its travel in
// the control's own pixels, so the numbers below are the drawing's (editor/CrossfaderRenderer.svelte
// and utils/crossfaderLayout.js): a 200 by 44 crossfader has a 180 px travel 10 px in, its centre
// line 22 px down.

import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';
import { readFileSync } from 'node:fs';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { BUILT_IN_CONTROL_SETS, getControlSet } from '../src/CE_Application/models/controlSets.js';
import { readControlPath, resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { EDITOR_PATHS } from '../src/CE_Application/models/controlSetDesigns.js';
import { CROSSFADER_DEVICE_PARTS, crossfaderDeviceDrawn } from '../src/CE_Application/models/crossfaderDeviceParts.js';
import { CROSSFADER_HANDLE_STYLES, crossfaderAsPartsPatch, crossfaderStyleFamily } from '../src/CE_Application/models/crossfaderFormParts.js';
import { crossfaderPartDrawing, crossfaderTravel } from '../src/CE_Application/utils/crossfaderParts.js';
import { crossfaderGains, crossfaderGeometry, crossfaderHandlePos } from '../src/CE_Application/utils/crossfaderLayout.js';
import { activePanelId, panels } from '../src/CE_Application/stores/panels.js';
import { applyCrossfaderAsParts, turnOffCrossfaderParts } from '../src/CE_Application/stores/controlSets.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';

const source = (path) => readFileSync(new URL(`../src/CE_Application/${path}`, import.meta.url), 'utf8');
const close = (actual, expected, message) => assert.ok(Math.abs(actual - expected) < 1e-6, `${message}: ${actual} is not ${expected}`);
const rect = (r, x, y, w, h, message) => {
  close(r.x, x, `${message} x`); close(r.y, y, `${message} y`); close(r.w, w, `${message} w`); close(r.h, h, `${message} h`);
};
// A crossfader drawn in `style` with its own parts, as Convert to Parts writes it.
function inParts(fields = {}) {
  const control = createControl('Crossfader');
  Object.assign(control._children.Crossfader, fields);
  for (const [path, value] of Object.entries(crossfaderAsPartsPatch(control))) setNestedValue(control, path, structuredClone(value));
  return control;
}
const drawing = (control, name, { width = 200, height = 44, mix = 0.25 } = {}) => crossfaderPartDrawing(control._children.Parts._children[name], {
  width, height, mix, vertical: control._children.Crossfader.orientation === 'vertical', law: control._children.Crossfader.law,
});

test('every crossfader has the nine parts, hidden, so it draws as it always did', () => {
  const control = createControl('Crossfader');
  assert.deepEqual(Object.keys(control._children.Parts._children), CROSSFADER_DEVICE_PARTS);
  assert.ok(CROSSFADER_DEVICE_PARTS.every((name) => control._children.Parts._children[name].visible === false));
  assert.equal(crossfaderDeviceDrawn(control), false);
  const [a, b] = [createControl('Crossfader'), createControl('Crossfader')];
  a._children.Parts._children.handle.visible = true;
  assert.equal(crossfaderDeviceDrawn(a), true, 'one part on is enough');
  assert.equal(b._children.Parts._children.handle.visible, false, 'two crossfaders do not share one parts object');
  assert.equal(crossfaderDeviceDrawn(createControl('Meter')), false, 'a meter is not a crossfader');
});

test('the parts sit where the drawing put the groove, the fills, the detent and the handle', () => {
  const control = inParts();
  // The drawing's own numbers, from the geometry the drag shares.
  const geom = crossfaderGeometry(200, 44, control, 10);
  const handle = crossfaderHandlePos(0.25, geom);
  rect(drawing(control, 'track').shown, 10, 17, 180, 10, 'the groove, 10 px thick about the centre line');
  rect(drawing(control, 'fillA').shown, 10, 17, handle.px - 10, 10, 'the A fill, from the A end to the handle');
  rect(drawing(control, 'fillB').shown, handle.px, 17, 190 - handle.px, 10, 'the B fill, from the handle to the B end');
  rect(drawing(control, 'detent').shown, 99.25, 15, 1.5, 14, 'the detent, 2 px past the groove each side');
  rect(drawing(control, 'handle').shown, handle.px - 14 * 0.34, 15, 14 * 0.68, 14, 'the default cap, 0.68 of its size along');
  assert.equal(control._children.Parts._children.gainA.visible, false, 'no gain bars unless asked');
  // At the ends a fill shows nothing, its other side all of the groove.
  assert.equal(drawing(control, 'fillA', { mix: 0 }).d, '');
  rect(drawing(control, 'fillB', { mix: 0 }).shown, 10, 17, 180, 10, 'all B at mix 0');
});

test('an upright crossfader is the same parts turned, A at the foot', () => {
  const control = inParts({ orientation: 'vertical' });
  const geom = crossfaderGeometry(44, 200, control, 10);
  const handle = crossfaderHandlePos(0.25, geom);
  const size = { width: 44, height: 200, mix: 0.25 };
  assert.equal(crossfaderTravel(44, 200, true).length, 180);
  rect(drawing(control, 'track', size).shown, 17, 10, 10, 180, 'the groove, upright');
  rect(drawing(control, 'fillA', size).shown, 17, handle.py, 10, 190 - handle.py, 'the A fill, from the foot up to the handle');
  rect(drawing(control, 'fillB', size).shown, 17, 10, 10, handle.py - 10, 'the B fill, from the handle to the top');
  rect(drawing(control, 'handle', size).shown, 15, handle.py - 14 * 0.34, 14, 14 * 0.68, 'the cap, as the drawing placed it');
});

test('the gain bars fill as far as each side\'s gain under the curve law, along the inner foot', () => {
  for (const law of ['equalPower', 'linear', 'sharp']) {
    const control = inParts({ showGains: true, law });
    const gains = crossfaderGains(0.25, law);
    rect(drawing(control, 'gainA').shown, 10, 31, gains.a * 90, 3, `${law}: A from the A end`);
    rect(drawing(control, 'gainB').shown, 190 - gains.b * 90, 31, gains.b * 90, 3, `${law}: B from the B end`);
  }
});

test('each handle style is the drawing\'s handle: its shape, sizes, border and what rides on it', () => {
  const handle = (style, extra = {}) => inParts({ handleStyle: style, ...extra })._children.Parts._children;
  const round = handle('round');
  assert.equal(round.handle.shape, 'ellipse');
  assert.deepEqual([round.handle._children.Layout.width, round.handle._children.Layout.height], [14, 14]);
  assert.equal(round.grip.visible, true, 'a dot in the A colour');
  assert.equal(round.grip._children.Background._children.Fill.colour, 'FF5B9BD5');
  const ring = handle('ring');
  assert.equal(ring.handle._children.Background._children.Fill.colour, 'FF1B1B1B', 'a ring is the groove\'s colour inside');
  assert.equal(ring.handle._children.Background._children.Border.thickness, 3);
  for (const [style, length] of [['blade', 12], ['block', 22]]) {
    const parts = handle(style, { handleSize: 34 });
    assert.deepEqual([parts.handle._children.Layout.width, parts.handle._children.Layout.height], [length, 34], style);
    assert.deepEqual([parts.handle.shadowOffsetX, parts.handle.shadowOffset, parts.handle.shadowColour], [2, 3, '66000000'], `${style}: its drop shadow`);
    assert.equal(parts.shine.visible, true);
    assert.equal(parts.shine.opacity, 0.3);
    assert.equal(parts.grip._children.Layout.width, length - 6, `${style}: a grip line 3 px short of each end`);
  }
  // Switching style keeps nothing of the last: no shadow, highlight or grip on a ring after a blade.
  const control = inParts({ handleStyle: 'blade' });
  control._children.Crossfader.handleStyle = 'ring';
  for (const [path, value] of Object.entries(crossfaderAsPartsPatch(control))) setNestedValue(control, path, structuredClone(value));
  const after = control._children.Parts._children;
  assert.deepEqual([after.handle.shadowOffsetX, after.handle.shadowOffset, after.shine.visible, after.grip.visible], [0, 0, false, false]);
});

test('every style writes only what a set may write, and lands on a factory crossfader', () => {
  for (const style of CROSSFADER_HANDLE_STYLES) {
    for (const showGains of [false, true]) {
      const family = crossfaderStyleFamily(style, { trackSize: 8, handleSize: 22, showGains });
      assert.deepEqual(Object.keys(family.parts).sort(), [...CROSSFADER_DEVICE_PARTS].sort(), `${style}: every part, on or off`);
      for (const [name, patch] of Object.entries(family.parts)) {
        for (const path of Object.keys(patch)) assert.ok(EDITOR_PATHS.some((re) => re.test(path)), `${style}: ${name}.${path}`);
      }
      const drawn = resolveControlForSet(createControl('Crossfader'), { ...getControlSet('graphite'), id: `test-${style}`, families: { Crossfader: family } });
      assert.equal(crossfaderDeviceDrawn(drawn), true, `${style}: drawn with its parts`);
      for (const [name, patch] of Object.entries(family.parts)) {
        for (const path of Object.keys(patch)) assert.notEqual(readControlPath(drawn, `Parts.${name}.${path}`), undefined, `${style}: ${name}.${path} lands`);
      }
    }
  }
  assert.equal(crossfaderStyleFamily('nonsense').parts.handle.shape, 'rect', 'an unknown style is the default cap');
});

test('the sets draw their crossfader with parts, in the direction\'s handle style', () => {
  let drawnBy = 0;
  for (const { id } of BUILT_IN_CONTROL_SETS) {
    const set = getControlSet(id);
    const parts = set.families?.Crossfader?.parts;
    if (!parts) continue;
    drawnBy += 1;
    const x = set.families.Crossfader.component;
    const control = resolveControlForSet(createControl('Crossfader'), set);
    assert.equal(crossfaderDeviceDrawn(control), true, `${id}: drawn with its parts`);
    const handle = control._children.Parts._children.handle;
    const style = x['Crossfader.handleStyle'];
    assert.equal(handle.shape, ['round', 'ring'].includes(style) ? 'ellipse' : 'rect', `${id}: a ${style} handle`);
    assert.equal(handle._children.Layout.height, x['Crossfader.handleSize'], `${id}: as big as the set made it`);
    assert.equal(control._children.Parts._children.gainA.visible, x['Crossfader.showGains'] === true, `${id}: gain bars where the set shows them`);
    assert.equal(control._children.Parts._children.track._children.Layout.height, x['Crossfader.trackSize'], `${id}: the set's groove`);
  }
  assert.ok(drawnBy >= 70, `the sets with a design direction draw it (${drawnBy})`);
});

test('Convert to Parts writes a crossfader\'s own look in one step, and Turn Parts Off puts the drawing back', () => {
  const crossfader = createControl('Crossfader', { Core: { id: 'x1' } });
  Object.assign(crossfader._children.Crossfader, { handleStyle: 'block', trackSize: 6, handleSize: 20, showGains: true, fillAColour: 'FF112233' });
  panels.set([{ id: 'faders', name: 'Faders', width: 400, height: 300, controlSet: { id: 'console' }, controlSets: [],
    controls: [crossfader, createControl('Knob', { Core: { id: 'k1' } })] }]);
  activePanelId.set('faders');
  try {
    assert.equal(applyCrossfaderAsParts(['x1', 'k1']), 1, 'only the crossfader');
    let control = get(panels)[0].controls[0];
    assert.equal(crossfaderDeviceDrawn(control), true);
    const parts = control._children.Parts._children;
    assert.equal(parts.fillA._children.Background._children.Fill.colour, 'FF112233', 'its own colours');
    assert.equal(parts.track._children.Layout.height, 6);
    assert.equal(parts.handle._children.Layout.width, 22, 'a block');
    assert.equal(parts.gainB.visible, true);
    // Pinned: Console's own handle does not draw over it.
    const resolved = resolveControlForSet(control, getControlSet('console'));
    assert.equal(resolved._children.Parts._children.handle._children.Layout.width, 22);
    assert.equal(resolved._children.Parts._children.fillA._children.Background._children.Fill.colour, 'FF112233');
    assert.equal(turnOffCrossfaderParts(['x1']), 1);
    control = get(panels)[0].controls[0];
    assert.equal(crossfaderDeviceDrawn(control), false);
    assert.equal(control._children.Crossfader.handleStyle, 'block', 'the handle style is kept for the drawing');
  } finally {
    panels.set([]);
    activePanelId.set(null);
  }
});

test('the renderer draws the parts and no words, and the canvas leaves the parts to it', () => {
  const renderer = source('editor/CrossfaderRenderer.svelte');
  assert.match(renderer, /crossfaderDeviceDrawn\(control\)/);
  assert.match(renderer, /\{#if partsDrawn\}\s*<CrossfaderDeviceParts parts=\{control\?\._children\?\.Parts\?\._children \?\? \{\}\} \{width\} \{height\} \{vertical\} mix=\{partsMix\} law=\{cfg\.law\} \{uid\} /);
  // Its A and B words are Labels of their own (decision 15): it draws no words, in either mode. What
  // its motion letters stays its own: the blend's readout and a side's name thrown at its end.
  assert.doesNotMatch(renderer, /<text\b(?! class="xfade-(readout|thrown)")/);
  assert.doesNotMatch(renderer, /cfg\.(labelA|labelB|showLabels|labelColour)/, 'reads none of the words\' fields');
  const canvas = source('editor/CanvasControl.svelte');
  assert.match(canvas, /CROSSFADER_DEVICE_TYPES\.has[\s\S]{0,80}renderPartEntries\.filter\(\(\[partName\]\) => !isCrossfaderDevicePart\(partName\)\)/);
  assert.match(source('sections/CrossfaderEditor.svelte'), /Convert to Parts[\s\S]*applyCrossfaderAsParts/);
});

test('a distance in % or px converts to the other unit on the crossfader as it is placed', async () => {
  const { convertCrossfaderUnit, crossfaderTravelOf } = await import('../src/CE_Application/utils/crossfaderParts.js');
  const control = createControl('Crossfader');
  Object.assign(control._children.Transform, { width: 300, height: 60 });
  const travel = crossfaderTravelOf(control);
  assert.deepEqual([travel.length, travel.across], [280, 40], '10 px in from each edge');
  assert.equal(convertCrossfaderUnit(20, 'px', 'percent', travel.length), 7.14);
  assert.equal(convertCrossfaderUnit(50, 'percent', 'px', travel.length), 140);
  assert.equal(convertCrossfaderUnit(12, 'px', 'px', travel.length), 12, 'the same unit is left alone');
  control._children.Crossfader.orientation = 'vertical';
  assert.deepEqual([crossfaderTravelOf(control).length, crossfaderTravelOf(control).across], [40, 280], 'upright, the travel runs down the height');
});

test('the Crossfader tab edits every part as the owner approved it, each field naming its property', () => {
  const tab = source('sections/CrossfaderEditor.svelte');
  assert.match(tab, /\{#if partsDrawn\}\s*<!--[^>]*-->\s*<CrossfaderPartsEditor \{control\} \/>/);
  // Drawn with its parts, the section's gain bars toggle goes: the gain bars are parts of their own.
  assert.match(tab, /partsDrawn \? CROSSFADER_FIELDS\.filter\(\(field\) => field\.key !== 'showGains'\)/);
  const editor = source('sections/CrossfaderPartsEditor.svelte');
  assert.match(editor, /\{#each CROSSFADER_DEVICE_PARTS as name \(name\)\}/);
  // Along, Length, Across and Thickness (decision 9), each in % or px.
  for (const [label, key, unit] of [['Along', 'x', 'xUnit'], ['Length', 'width', 'widthUnit'], ['Across', 'y', 'yUnit'], ['Thickness', 'height', 'heightUnit']]) {
    assert.ok(editor.includes(`{@render distanceCell('${label}', '${key}', '${unit}'`), label);
  }
  assert.doesNotMatch(editor, /label="(X|Y|W|H) %"/, 'no X, Y, Width and Height');
  assert.match(editor, /path=\{`\$\{prefix\}\.Layout\.\$\{valueKey\}`\}/);
  const keys = ['follows', 'motion', 'source', 'visible', 'shape', 'shapeDepth', 'Background.Corners.radius', 'pattern', 'patternCount',
    'patternRows', 'Layout.anchorX', 'Layout.anchorY', 'zIndex', 'Background.Fill.solidEnabled', 'opacity', 'Background.Effects.Material.kind',
    'Background.Border.thickness', 'Background.Fill.gradientEnabled', 'shadowOffsetX', 'shadowOffset', 'shadowBlur'];
  for (const key of keys) assert.ok(editor.includes(`path={\`\${prefix}.${key}\`}`), key);
  for (const key of ['Background.Fill.colour', 'Background.Border.colour', 'shadowColour']) assert.ok(editor.includes(`\`\${prefix}.${key}\``), key);
  const cells = editor.match(/<PropertyCell /g).length;
  assert.equal((editor.match(/<PropertyCell [^>]*(path=|\{path\})/g) ?? []).length, cells, 'every cell names its path');
  // Colours through the Colors dock, a gradient through the Gradient dock; no picker of their own.
  assert.doesNotMatch(editor, /type="color"/);
  assert.match(editor, /openFillGradientEditor\(\{/);
});

test('a crossfader whose look the author changed keeps it: the set\'s parts apply only to an untouched one', async () => {
  const { CROSSFADER_FACTORY_LOOK, CROSSFADER_LOOK_FIELDS } = await import('../src/CE_Application/models/crossfaderFormParts.js');
  // The factory look the gate falls back to is the section's own default.
  const factory = createControl('Crossfader')._children.Crossfader;
  for (const key of CROSSFADER_LOOK_FIELDS) assert.equal(factory[key], CROSSFADER_FACTORY_LOOK[key], key);
  const set = getControlSet('console');
  assert.ok(set.families.Crossfader.partsOnlyWhere, 'the set names the fields its parts are made from');
  const drawn = (fields) => {
    const control = createControl('Crossfader');
    Object.assign(control._children.Crossfader, fields);
    return resolveControlForSet(control, set);
  };
  assert.equal(crossfaderDeviceDrawn(drawn({})), true, 'untouched: the set\'s parts');
  // The review's case: a round 40 px handle and a red A fill, on a set of blades.
  const authored = drawn({ handleStyle: 'round', handleSize: 40, fillAColour: 'FFFF0000' });
  assert.equal(crossfaderDeviceDrawn(authored), false, 'drawn from its fields, as before the set had parts');
  assert.deepEqual([authored._children.Crossfader.handleStyle, authored._children.Crossfader.handleSize, authored._children.Crossfader.fillAColour], ['round', 40, 'FFFF0000']);
  // One changed field is enough; the rest still follow the set.
  const red = drawn({ fillAColour: 'FFFF0000' });
  assert.equal(crossfaderDeviceDrawn(red), false);
  assert.equal(red._children.Crossfader.handleStyle, set.families.Crossfader.component['Crossfader.handleStyle']);
  // A field the author pinned at the factory value counts as changed too.
  const pinned = createControl('Crossfader');
  pinned._children.Core.setOverrides = ['Crossfader.handleStyle'];
  assert.equal(crossfaderDeviceDrawn(resolveControlForSet(pinned, set)), false);
  // A crossfader the author converted keeps its own parts, whatever its fields hold.
  const converted = inParts({ handleStyle: 'ring', fillAColour: 'FF00FF00' });
  converted._children.Core.setOverrides = Object.keys(crossfaderAsPartsPatch(converted));
  const resolved = resolveControlForSet(converted, set);
  assert.equal(crossfaderDeviceDrawn(resolved), true);
  assert.equal(resolved._children.Parts._children.fillA._children.Background._children.Fill.colour, 'FF00FF00');
});

test('the A and B words are Labels attached to the crossfader, which shows them and draws none', async () => {
  const { shownText } = await import('../src/CE_Application/utils/labelText.js');
  const { makeAttachedLabel } = await import('../src/CE_Application/utils/attachedLabelFactory.js');
  const { labelShows } = await import('../src/CE_Application/utils/labelShows.js');
  const control = createControl('Crossfader', { Core: { id: 'x1' } });
  Object.assign(control._children.Transform, { x: 100, y: 50, width: 200, height: 44 });
  // The words stay the crossfader's: scripts set them (labelA, labelB), and a Label shows them.
  assert.deepEqual([shownText(control, 'start'), shownText(control, 'end')], ['A', 'B']);
  control._children.Crossfader.labelA = 'DRY';
  assert.equal(shownText(control, 'start'), 'DRY');
  assert.equal(shownText(control, 'value'), '', 'a crossfader shows only its two words and its name');
  // The settings for drawing them are out of the model and the sets.
  const factory = createControl('Crossfader')._children.Crossfader;
  assert.equal('showLabels' in factory, false);
  assert.equal('labelColour' in factory, false);
  assert.ok(!EDITOR_PATHS.some((re) => re.test('Crossfader.labelColour')), 'no set writes a label colour');
  for (const { id } of BUILT_IN_CONTROL_SETS) {
    assert.equal(getControlSet(id).families?.Crossfader?.component?.['Crossfader.labelColour'], undefined, id);
  }
  // A Label for each end: attached, showing it, lettered as a range's end, under the end of the travel.
  const a = makeAttachedLabel(control, 'start');
  const b = makeAttachedLabel(control, 'end');
  for (const [label, shows] of [[a, 'start'], [b, 'end']]) {
    assert.equal(label._children.Core.attachedTo, 'x1');
    assert.equal(labelShows(label), shows);
    assert.equal(label._children.Text._children.Fill.colour, '{text.label}', 'not a knob handle\'s colour');
  }
  assert.deepEqual([a._children.Transform.x, a._children.Transform.y, a._children.ContentLayout.horizontalAlign], [110, 96, 'left'], 'A under the A end, 10 px in');
  assert.equal(b._children.Transform.x + b._children.Transform.width, 290, 'B ends under the B end, 10 px in');
  assert.equal(b._children.ContentLayout.horizontalAlign, 'right');
  // Upright: beside the ends, A at the foot.
  control._children.Crossfader.orientation = 'vertical';
  Object.assign(control._children.Transform, { width: 44, height: 200 });
  const upA = makeAttachedLabel(control, 'start')._children.Transform;
  const upB = makeAttachedLabel(control, 'end')._children.Transform;
  assert.equal(upA.x, 146);
  assert.ok(upA.y > upB.y, 'A at the foot, B at the top');
  // The Crossfader tab adds them, and the starters come with them.
  const tab = source('sections/CrossfaderEditor.svelte');
  assert.match(tab, /<AttachedLabelsEditor \{control\} \/>/);
  assert.doesNotMatch(tab, /showLabels/);
  assert.match(source('sections/AttachedLabelsEditor.svelte'), /isCrossfader \? \['start', 'end', 'name'\]/);
  const starter = source('models/controlSetStarter.js');
  assert.equal((starter.match(/attach\(crossfader, ?'start'\);\s*attach\(crossfader, ?'end'\);/g) ?? []).length, 2, 'both starter layouts');
});
