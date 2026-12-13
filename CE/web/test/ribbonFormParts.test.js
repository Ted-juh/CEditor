// The ribbon's, pitch wheel's and mod wheel's styles become their own parts
// (docs/design/changeable-control-sets.md, piece B), as the crossfader's handle styles did. The
// numbers below are the drawing's (editor/RibbonRenderer.svelte, utils/ribbonLayout.js): a 44 by 160
// upright ribbon has a 28 by 144 travel 8 px in.

import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';
import { readFileSync } from 'node:fs';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { BUILT_IN_CONTROL_SETS, getControlSet } from '../src/CE_Application/models/controlSets.js';
import { readControlPath, resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { EDITOR_PATHS } from '../src/CE_Application/models/controlSetDesigns.js';
import { RIBBON_DEVICE_PARTS, RIBBON_DEVICE_TYPES, ribbonDeviceDrawn } from '../src/CE_Application/models/ribbonDeviceParts.js';
import { RIBBON_LOOK_FIELDS, RIBBON_STYLES, ribbonAsPartsPatch, ribbonStyleFamily } from '../src/CE_Application/models/ribbonFormParts.js';
import { ribbonDrawnParts, ribbonGradientAngle, ribbonPartDrawing, ribbonPartShown } from '../src/CE_Application/utils/ribbonParts.js';
import { ribbonGeometry, ribbonIndicator } from '../src/CE_Application/utils/ribbonLayout.js';
import { activePanelId, panels } from '../src/CE_Application/stores/panels.js';
import { applyRibbonAsParts, turnOffRibbonParts } from '../src/CE_Application/stores/controlSets.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';

const source = (path) => readFileSync(new URL(`../src/CE_Application/${path}`, import.meta.url), 'utf8');
const close = (actual, expected, message) => assert.ok(Math.abs(actual - expected) < 1e-6, `${message}: ${actual} is not ${expected}`);
const rect = (r, x, y, w, h, message) => {
  close(r.x, x, `${message} x`); close(r.y, y, `${message} y`); close(r.w, w, `${message} w`); close(r.h, h, `${message} h`);
};
function inParts(type = 'Ribbon', fields = {}) {
  const control = createControl(type);
  Object.assign(control._children.Ribbon, fields);
  for (const [path, value] of Object.entries(ribbonAsPartsPatch(control))) setNestedValue(control, path, structuredClone(value));
  return control;
}
const drawing = (control, name, { width = 44, height = 160, value = 0.25, bipolar = false, touched = false } = {}) => ribbonPartDrawing(
  control._children.Parts._children[name],
  { width, height, control, vertical: control._children.Ribbon.orientation !== 'horizontal', value, bipolar, touched },
);

test('every ribbon, pitch wheel and mod wheel has the nine parts, hidden, so it draws as it always did', () => {
  for (const type of RIBBON_DEVICE_TYPES) {
    const control = createControl(type);
    assert.deepEqual(Object.keys(control._children.Parts._children), RIBBON_DEVICE_PARTS, type);
    assert.equal(ribbonDeviceDrawn(control), false, type);
  }
  const [a, b] = [createControl('Ribbon'), createControl('Ribbon')];
  a._children.Parts._children.body.visible = true;
  assert.equal(ribbonDeviceDrawn(a), true);
  assert.equal(b._children.Parts._children.body.visible, false, 'two ribbons do not share one parts object');
});

test('a strip\'s parts sit where the drawing put its groove, fill and line', () => {
  const control = inParts('Ribbon', { style: 'ribbon' });
  const geom = ribbonGeometry(44, 160, 8, control);
  const at = ribbonIndicator(0.25, geom, true).axis;
  rect(drawing(control, 'body').shown, 8, 8, 28, 144, 'the groove');
  close(drawing(control, 'body').radius, 28 * 0.18, 'its corners 18% of its width');
  rect(drawing(control, 'fill').shown, 8, at, 28, 152 - at, 'the fill, from the foot up to the value');
  rect(drawing(control, 'indicator').shown, 8, at - 1.5, 28, 3, 'the line at the value');
  // Bipolar, the fill runs from the middle.
  rect(drawing(control, 'fill', { bipolar: true }).shown, 8, 80, 28, at - 80, 'from the middle down to the value');
});

test('a wheel\'s notch, a realistic wheel\'s slot, grip lines and rim', () => {
  const control = inParts('PitchWheel', { style: 'wheel3d' });
  const at = ribbonIndicator(0.25, ribbonGeometry(44, 160, 8, control), true).axis;
  rect(drawing(control, 'indicator').shown, 9, at - 3, 26, 6, 'the notch: twice the size along, 1 px short of each side');
  rect(drawing(control, 'bezel').shown, 6, 6, 32, 148, 'the slot, 2 px round the wheel');
  rect(drawing(control, 'rim').shown, 8.5, 8.5, 27, 143, 'the rim, half a pixel in');
  const ridges = drawing(control, 'ridges');
  assert.ok(ridges.lines.length > 0 && ridges.lines.length % 2 === 0, 'a line and its highlight for each ridge');
  assert.ok(ridges.lines.every((line) => line.x1 === 8 && line.x2 === 36), 'across the wheel');
  // They scroll as it turns.
  assert.notDeepEqual(drawing(control, 'ridges', { value: 0.5 }).lines.map((l) => l.y1), ridges.lines.map((l) => l.y1));
  // A gradient turns with an upright ribbon.
  assert.equal(ribbonGradientAngle(180, true), 90);
  assert.equal(ribbonGradientAngle(180, false), 180);
});

test('a part shows always, only while touched with the glow on, only while not, or only when bipolar', () => {
  const control = inParts('ModWheel', { style: 'wheel3d' });
  const parts = control._children.Parts._children;
  const names = (state) => ribbonDrawnParts(parts, state).map(([name]) => name);
  assert.deepEqual(names({}), ['bezel', 'body', 'ridges', 'shade', 'indicator', 'rim']);
  assert.ok(names({ bipolar: true }).includes('centre'), 'the centre mark when bipolar');
  const touched = names({ touched: true, glow: true });
  assert.ok(touched.includes('glow') && !touched.includes('rim'), 'touched: the glow ring in place of the rim');
  assert.equal(touched.at(-1), 'glow', 'over the notch, as the drawing put it');
  assert.ok(!names({ touched: true, glow: false }).includes('glow'), 'not with the glow off');
  assert.equal(ribbonPartShown({ ...parts.indicator, visible: false }, {}), false);
  // The notch brightens while touched.
  assert.equal(drawing(control, 'indicator').opacity, 0.85);
  assert.equal(drawing(control, 'indicator', { touched: true }).opacity, 1);
});

test('every style writes only what a set may write, and lands on a factory ribbon of each type', () => {
  for (const style of RIBBON_STYLES) {
    const family = ribbonStyleFamily(style, { indicatorSize: 8 });
    assert.deepEqual(Object.keys(family.parts).sort(), [...RIBBON_DEVICE_PARTS].sort(), `${style}: every part, on or off`);
    for (const [name, patch] of Object.entries(family.parts)) {
      for (const path of Object.keys(patch)) assert.ok(EDITOR_PATHS.some((re) => re.test(path)), `${style}: ${name}.${path}`);
    }
    for (const type of RIBBON_DEVICE_TYPES) {
      const drawn = resolveControlForSet(createControl(type), { ...getControlSet('graphite'), id: `test-${style}`, families: { [type]: family } });
      assert.equal(ribbonDeviceDrawn(drawn), true, `${type} ${style}`);
      for (const [name, patch] of Object.entries(family.parts)) {
        for (const path of Object.keys(patch)) assert.notEqual(readControlPath(drawn, `Parts.${name}.${path}`), undefined, `${type} ${style}: ${name}.${path}`);
      }
    }
  }
  assert.equal(ribbonStyleFamily('strip').parts.fill.visible, true, 'the sets\' "strip" is the flat strip');
});

test('the sets draw their ribbons with parts in the direction\'s style, and an author\'s change keeps the fields', () => {
  let drawnBy = 0;
  for (const { id } of BUILT_IN_CONTROL_SETS) {
    const set = getControlSet(id);
    for (const type of RIBBON_DEVICE_TYPES) {
      if (!set.families?.[type]?.parts) continue;
      drawnBy += 1;
      const control = resolveControlForSet(createControl(type), set);
      assert.equal(ribbonDeviceDrawn(control), true, `${id} ${type}`);
      const style = set.families[type].component['Ribbon.style'];
      assert.equal(control._children.Parts._children.ridges.visible, style === 'wheel3d', `${id} ${type}: ${style}`);
    }
  }
  assert.ok(drawnBy >= 200, `three types in the sets with a direction (${drawnBy})`);
  const set = getControlSet('console');
  assert.deepEqual(Object.keys(set.families.Ribbon.partsOnlyWhere).sort(), RIBBON_LOOK_FIELDS.map((key) => `Ribbon.${key}`).sort());
  const authored = createControl('Ribbon');
  authored._children.Ribbon.fillColour = 'FFFF0000';
  assert.equal(ribbonDeviceDrawn(resolveControlForSet(authored, set)), false, 'a changed colour keeps it drawn from its fields');
});

test('Convert to Parts writes a ribbon\'s own look in one step, and Turn Parts Off puts the drawing back', () => {
  const ribbon = createControl('Ribbon', { Core: { id: 'r1' } });
  Object.assign(ribbon._children.Ribbon, { style: 'wheel', indicatorSize: 5, indicatorColour: 'FF112233' });
  panels.set([{ id: 'ribbons', name: 'Ribbons', width: 400, height: 300, controlSet: { id: 'console' }, controlSets: [],
    controls: [ribbon, createControl('Knob', { Core: { id: 'k1' } })] }]);
  activePanelId.set('ribbons');
  try {
    assert.equal(applyRibbonAsParts(['r1', 'k1']), 1, 'only the ribbon');
    let control = get(panels)[0].controls[0];
    assert.equal(ribbonDeviceDrawn(control), true);
    const notch = control._children.Parts._children.indicator;
    assert.equal(notch._children.Background._children.Fill.colour, 'FF112233', 'its own colours');
    assert.equal(notch._children.Layout.width, 10, 'twice its indicator size');
    assert.equal(turnOffRibbonParts(['r1']), 1);
    control = get(panels)[0].controls[0];
    assert.equal(ribbonDeviceDrawn(control), false);
  } finally {
    panels.set([]);
    activePanelId.set(null);
  }
});

test('the renderer draws the parts, the canvas leaves them to it, and the tab converts', () => {
  const renderer = source('editor/RibbonRenderer.svelte');
  assert.match(renderer, /\{#if partsDrawn\}\s*<RibbonDeviceParts /);
  assert.match(source('editor/CanvasControl.svelte'), /RIBBON_DEVICE_TYPES\.has[\s\S]{0,80}renderPartEntries\.filter\(\(\[partName\]\) => !isRibbonDevicePart\(partName\)\)/);
  const tab = source('sections/RibbonEditor.svelte');
  assert.match(tab, /Convert to Parts[\s\S]*applyRibbonAsParts/);
  assert.match(tab, /partsDrawn \? RIBBON_FIELDS\.filter\(\(field\) => field\.key !== 'style'\)/);
});

test('the Ribbon tab edits every part as the owner approved it, each field naming its property', () => {
  const tab = source('sections/RibbonEditor.svelte');
  assert.match(tab, /\{#if partsDrawn\}\s*<!--[^>]*-->\s*<RibbonPartsEditor \{control\} \/>/);
  const editor = source('sections/RibbonPartsEditor.svelte');
  assert.match(editor, /\{#each RIBBON_DEVICE_PARTS as name \(name\)\}/);
  // Along, Length, Across and Thickness, as the crossfader's (decision 9), and how far a part grows.
  for (const [label, key, unit] of [['Along', 'x', 'xUnit'], ['Length', 'width', 'widthUnit'], ['Across', 'y', 'yUnit'], ['Thickness', 'height', 'heightUnit']]) {
    assert.ok(editor.includes(`{@render distanceCell('${label}', '${key}', '${unit}'`), label);
  }
  // The grip lines and their highlights are one part, edited in its Ridges section (decision 13).
  assert.match(editor, /\{#if ridged\}\s*<PropertySection title="Ridges"/);
  const keys = ['follows', 'motion', 'touch', 'onlyBipolar', 'activeOpacity', 'patternCount', 'edgeOpacity', 'activeEdgeOpacity', 'visible', 'shape',
    'shapeDepth', 'Background.Corners.radius', 'cornerUnit', 'pattern', 'patternRows', 'growAlong', 'growAcross', 'Layout.anchorX', 'Layout.anchorY',
    'zIndex', 'Background.Fill.solidEnabled', 'opacity', 'Background.Effects.Material.kind', 'Background.Border.thickness',
    'Background.Fill.gradientEnabled', 'shadowOffsetX', 'shadowOffset', 'shadowBlur'];
  for (const key of keys) assert.ok(editor.includes(`path={\`\${prefix}.${key}\`}`), key);
  for (const key of ['Background.Fill.colour', 'Background.Border.colour', 'shadowColour', 'activeColour']) assert.ok(editor.includes(`\`\${prefix}.${key}\``), key);
  const cells = editor.match(/<PropertyCell /g).length;
  assert.equal((editor.match(/<PropertyCell [^>]*(path=|\{path\})/g) ?? []).length, cells, 'every cell names its path');
  assert.doesNotMatch(editor, /type="color"/);
});

test('the caption and the value are Labels attached to the ribbon, which shows them and draws no text', async () => {
  const { shownText } = await import('../src/CE_Application/utils/labelText.js');
  const { makeAttachedLabel } = await import('../src/CE_Application/utils/attachedLabelFactory.js');
  const { labelShows } = await import('../src/CE_Application/utils/labelShows.js');
  const control = createControl('PitchWheel', { Core: { id: 'r1' } });
  Object.assign(control._children.Transform, { x: 100, y: 50, width: 44, height: 160 });
  // The caption stays the ribbon's (Ribbon.label, which scripts set), and a Label shows it.
  assert.equal(shownText(control, 'text'), '');
  control._children.Ribbon.label = 'PITCH';
  assert.equal(shownText(control, 'text'), 'PITCH');
  // The value as the readout printed it: -1 to 1 while bipolar, in its places, live while touched.
  assert.equal(shownText(control, 'value'), '0.00');
  control._children.Ribbon.valuePrecision = 1;
  control._children.Ribbon.__value = 0.75;
  assert.equal(shownText(control, 'value'), '0.5');
  control._children.Ribbon.bipolar = false;
  assert.equal(shownText(control, 'value'), '0.8');
  assert.equal(shownText(control, 'min'), '', 'a ribbon shows its caption, its value and its name');
  // The settings for drawing them are out of the model, the sets and the tab.
  for (const type of RIBBON_DEVICE_TYPES) {
    const factory = createControl(type)._children.Ribbon;
    assert.equal('showValue' in factory, false, type);
    assert.equal('labelColour' in factory, false, type);
    for (const { id } of BUILT_IN_CONTROL_SETS) assert.equal(getControlSet(id).families?.[type]?.component?.['Ribbon.labelColour'], undefined, `${id} ${type}`);
  }
  assert.ok(!EDITOR_PATHS.some((re) => re.test('Ribbon.labelColour')), 'no set writes a label colour');
  // The travel keeps no room for text: it is the box less the 8 px pad on every side.
  assert.deepEqual(ribbonGeometry(44, 160, 8, control), { x0: 8, y0: 8, w: 28, h: 144 });
  // A caption Label under the ribbon in the ribbon's own lettering, a value Label over it, and a name
  // Label a line above the value, all attached and centred on it.
  const caption = makeAttachedLabel(control, 'text');
  const value = makeAttachedLabel(control, 'value');
  const name = makeAttachedLabel(control, 'name');
  for (const [label, shows] of [[caption, 'text'], [value, 'value'], [name, 'name']]) {
    assert.equal(label._children.Core.attachedTo, 'r1');
    assert.equal(labelShows(label), shows);
    const t = label._children.Transform;
    close(t.x + t.width / 2, 122, `${shows} centred on the ribbon`);
  }
  assert.equal(caption._children.Transform.y, 212, 'the caption 2 px under the ribbon');
  assert.equal(caption._children.Text._children.Fill.colour, control._children.Text._children.Fill.colour, 'in the ribbon\'s text colour');
  const v = value._children.Transform;
  assert.equal(v.y + v.height, 48, 'the value 2 px over the ribbon');
  const n = name._children.Transform;
  assert.ok(n.y + n.height < v.y, 'the name clear of the value');
  // The renderer draws no text of its own, in either mode (but the value its motion throws), and the
  // Ribbon tab adds the Labels.
  const renderer = source('editor/RibbonRenderer.svelte');
  assert.doesNotMatch(renderer, /<text\b(?! class="wheel-thrown")/);
  assert.doesNotMatch(renderer, /cfg\.(label|showValue|labelColour|valuePrecision)\b/, 'reads none of the text\'s fields');
  const tab = source('sections/RibbonEditor.svelte');
  assert.match(tab, /<AttachedLabelsEditor \{control\} \/>/);
  assert.match(tab, /label="Caption"[^>]*path="Ribbon\.label"/);
  assert.match(source('sections/AttachedLabelsEditor.svelte'), /isRibbon \? \['text', 'value', 'name'\]/);
});

test('a part with a gradient and a finish, an image or an overlay paints the gradient once', async () => {
  // The full fill (SliderShapeFill) leaves the gradient to the part's own SVG gradient, which turns
  // with an upright control. It painted it as well, so a translucent gradient showed twice as dark.
  const { render } = await import('svelte/server');
  const { default: RibbonDeviceParts } = await import('../src/CE_Application/editor/RibbonDeviceParts.svelte');
  const { default: CrossfaderDeviceParts } = await import('../src/CE_Application/editor/CrossfaderDeviceParts.svelte');
  const { default: MeterDeviceParts } = await import('../src/CE_Application/editor/MeterDeviceParts.svelte');
  const { createRibbonDeviceParts } = await import('../src/CE_Application/models/ribbonDeviceParts.js');
  const { createCrossfaderDeviceParts } = await import('../src/CE_Application/models/crossfaderDeviceParts.js');
  const gradient = { type: 'linear', angle: 180, stops: [{ position: 0, color: 'FF000000' }, { position: 100, color: 'FFFFFFFF' }] };
  const only = (parts, name) => {
    const part = structuredClone(parts._children[name]);
    part.visible = true;
    Object.assign(part._children.Background._children.Fill, { gradientEnabled: true, gradient, overlayEnabled: true });
    return { [name]: part };
  };
  const painted = (html) => ({ css: (html.match(/linear-gradient\(/g) ?? []).length, svg: (html.match(/<linearGradient/g) ?? []).length });
  const meter = createControl('Meter');
  const meterPart = Object.keys(meter._children.Parts._children)[0];
  const drawings = {
    ribbon: render(RibbonDeviceParts, { props: { parts: only(createRibbonDeviceParts(), 'body'), width: 44, height: 160, control: createControl('Ribbon'), vertical: true, value: 0.5 } }).body,
    crossfader: render(CrossfaderDeviceParts, { props: { parts: only(createCrossfaderDeviceParts(), 'track'), width: 200, height: 44 } }).body,
    meter: render(MeterDeviceParts, { props: { parts: only(meter._children.Parts, meterPart), p: 0.5, meter: meter._children.Meter } }).body,
  };
  for (const [name, html] of Object.entries(drawings)) assert.deepEqual(painted(html), { css: 0, svg: 1 }, name);
});
