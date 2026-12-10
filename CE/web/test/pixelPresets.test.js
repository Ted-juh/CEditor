// The Pixel Display's presets and showcase panels (utils/pixelPresets.js, scripts/componentPanels.js;
// docs/design/component-presets.md, The Pixel Display): the catalogue, what a file of one keeps, the
// refusals, and the seven panels, each display wearing its preset, every caption legible.
import test from 'node:test';
import assert from 'node:assert/strict';

import { PIXEL_PHASES, PIXEL_PRESETS, PIXEL_PRESET_GROUPS } from '../src/CE_Application/utils/pixelPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, pixelScreenRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import {
  BUTTON_PANELS, CHOICE_PANELS, KEYBOARD_PANELS, KNOB_PANELS, LCD_PANELS, METER_PANELS, PIXEL_PANELS, SLIDER_PANELS,
} from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => PIXEL_PRESETS.find((e) => e.slug === slug);
const display = (pixel = {}) => {
  const control = createControl('PixelDisplay');
  Object.assign(control._children.Pixel, pixel);
  return control;
};
const words = { id: 'w', kind: 'static', text: 'HI', x: 0, y: 0, w: 60, h: 8 };
const bar = { id: 'b', kind: 'hbar', x: 0, y: 20, w: 60, h: 8 };

test('the catalogue: eight groups in order, 42 presets under Pixel Display, each surviving its own file, last in the library', () => {
  assert.deepEqual(PIXEL_PRESET_GROUPS.map((g) => g.id), ['attention', 'screens', 'power', 'change', 'pages', 'elements', 'phosphor', 'backlight']);
  assert.equal(PIXEL_PRESETS.length, 42);
  for (const entry of PIXEL_PRESETS) {
    assert.equal(entry.id, `ce:pixel:${entry.slug}`);
    assert.equal(entry.preset.category, 'Pixel Display');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
  }
  const pixel = COMPONENT_PRESETS.find((entry) => entry.component === 'Pixel Display');
  assert.equal(COMPONENT_PRESETS[COMPONENT_PRESETS.indexOf(pixel) - 1].component, 'Keyboard', 'after the Keyboard');
  assert.equal(pixel.groups.reduce((n, g) => n + g.entries.length, 0), 42);
  const phase = (n) => PIXEL_PRESETS.filter((e) => PIXEL_PHASES[e.group] === n && !(e.group === 'pages' && !['fade', 'slide'].includes(e.slug)));
  assert.equal(phase(1).length, 14, 'phase 1: Attention, Screens, the fade and the slide');
});

test('all but Attention are settings, of the Pixel section alone; the page fade and slide give way to no dot effect', () => {
  for (const entry of PIXEL_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^Pixel\./, entry.slug);
  }
  for (const entry of PIXEL_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.equal(byId('fade').preset.fields['Pixel.pageEffect'], 'off');
  assert.equal(byId('colour-plasma').preset.fields['Pixel.animColour'], true);
  assert.deepEqual(byId('test-signal').preset.fields, { 'Pixel.testSignal': 'program' });
});

test('a preset file keeps only words, ranges and switches the Pixel Display knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Pixel.changeEffect': 'explode' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Pixel.afterglowMs': 90000 }).fields, { 'Pixel.afterglowMs': 3000 });
  assert.deepEqual(read({ 'Pixel.idleDim': 6000 }).fields, { 'Pixel.idleDim': 600 });
  assert.deepEqual(read({ 'Pixel.pageEffect': 'pixelate', 'Pixel.burnIn': 'yes' }).fields, { 'Pixel.pageEffect': 'pixelate' });
  assert.deepEqual(read({ 'Pixel.testSignal': '' }).fields, { 'Pixel.testSignal': '' });
});

test('a preset that would play on nothing is refused, with the reason', () => {
  const refuses = (slug, pixel) => pixelScreenRefuses(byId(slug).preset, display(pixel));
  assert.match(refuses('dim-when-idle', { backlightOn: false, elements: [words] }), /glass has none/);
  assert.equal(refuses('dim-when-idle', { backlightOn: true, elements: [words] }), '');
  for (const slug of ['wipe', 'fade', 'cascade']) assert.match(refuses(slug, { elements: [words] }), /no pages/, slug);
  const paged = { layouts: [{ id: 'a', name: 'A', elements: [words] }] };
  assert.equal(refuses('wipe', paged), '');
  assert.match(refuses('flash-on-message', paged), /none: add one under Pages/);
  assert.match(refuses('roll', { elements: [bar] }), /shows no words/);
  assert.equal(refuses('roll', paged), '', 'words on a page count');
  assert.match(refuses('smooth-bars', { elements: [words] }), /has none/);
  assert.match(refuses('marquee', { elements: [{ ...words, w: 0 }] }), /give a text element a width/);
  assert.match(refuses('test-signal', { elements: [{ ...bar, sourceId: 'ctl_1' }] }), /has a source/);
  assert.equal(refuses('test-signal', { elements: [bar] }), '');
  assert.equal(refuses('plasma', {}), '', 'its own layer plays on an empty screen');
  // And a Pixel preset on a knob: it has no Pixel section to set.
  const knob = createControl('Knob');
  assert.equal(applyPresetPatch(knob, byId('roll').preset).patch, null);
});

const taken = () => new Set([...KNOB_PANELS, ...SLIDER_PANELS, ...BUTTON_PANELS, ...CHOICE_PANELS, ...METER_PANELS, ...LCD_PANELS, ...KEYBOARD_PANELS].map(([, make]) => make().controlSet.id));

test('the showcase: seven panels, each in a set no other component uses, every display wearing its preset', () => {
  assert.deepEqual(PIXEL_PANELS.map(([id]) => id), ['pixel-attention', 'pixel-screens', 'pixel-power', 'pixel-change', 'pixel-pages', 'pixel-elements', 'pixel-phosphor']);
  const others = taken();
  const seen = new Set();
  const groupsOf = { 'pixel-power': ['power', 'backlight'] };
  let displays = 0;
  for (const [id, make] of PIXEL_PANELS) {
    const panel = make();
    const set = panel.controlSet.id;
    assert.ok(!others.has(set) && !seen.has(set), `${id}: ${set} is its own`);
    seen.add(set);
    const groups = groupsOf[id] ?? [id.slice('pixel-'.length)];
    const entries = PIXEL_PRESETS.filter((e) => groups.includes(e.group));
    const shown = panel.controls.filter((c) => c._children.Core.controlType === 'PixelDisplay');
    assert.deepEqual(shown.map((c) => c._children.Core.name), entries.map((e) => pascal(e.slug)), id);
    for (const entry of entries) {
      const d = shown.find((c) => c._children.Core.name === pascal(entry.slug));
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(d._children.Pixel[path.slice('Pixel.'.length)], value, `${entry.slug}: ${path}`);
      for (const name of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(d._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${name} linked`);
      }
      // As its set draws it, nothing it wears is refused (the panel's own `wear` would have thrown).
      assert.equal(pixelScreenRefuses(entry.preset, resolveControlForSet(d, getControlSet(set))), '', entry.slug);
      displays += 1;
    }
    // It carries what its controls follow: a preset's animations, or the settings it set (utils/presetSettings.js).
    const animated = entries.filter((e) => Object.keys(e.preset.animations).length || Object.keys(e.preset.fields ?? {}).length).map((e) => e.id).sort();
    assert.deepEqual((panel.animationPresets ?? []).map((p) => p.id).sort(), animated, `${id} carries what it wears`);
  }
  assert.equal(displays, 42);
});

test('every element sits on its 128 by 64 screen, and every name a script calls is on its panel', () => {
  for (const [id, make] of PIXEL_PANELS) {
    const panel = make();
    const names = new Set(panel.controls.map((c) => c._children.Core.name));
    for (const d of panel.controls.filter((c) => c._children.Core.controlType === 'PixelDisplay')) {
      const p = d._children.Pixel;
      assert.deepEqual([p.pixelsW, p.pixelsH], [128, 64]);
      const all = [...(p.elements ?? []), ...(p.layouts ?? []).flatMap((l) => l.elements)];
      assert.ok(all.length || id === 'pixel-screens', `${id} ${d._children.Core.name} shows something`);
      for (const el of all) {
        assert.ok(el.x >= 0 && el.y >= 0 && el.y + el.h <= 64 && el.x + el.w <= 128, `${id} ${d._children.Core.name} ${el.id}: ${el.x},${el.y} ${el.w}x${el.h}`);
        if (el.sourceId) assert.ok(panel.controls.some((c) => c._children.Core.id === el.sourceId), `${el.id} reads a control on the panel`);
      }
      assert.equal(new Set(all.map((el) => el.id)).size, all.length, 'ids are its own');
    }
    // The arrays a script is written with (its knobs, its displays) name controls the panel has:
    // the first build wrote them before the tiles had made any, and every script turned nothing.
    for (const script of panel.scripts ?? []) {
      const lists = [...script.source.matchAll(/^const \w+ = (\[.*\]);$/gm)].map((m) => JSON.parse(m[1]));
      for (const list of lists) {
        assert.ok(list.length, `${id} ${script.name}: an empty list`);
        for (const item of list) assert.ok(names.has(Array.isArray(item) ? item[0] : item), `${id} ${script.name}: ${item}`);
      }
    }
  }
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Pixel Display panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of PIXEL_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 42 * 3, `${captions} captions`);
});
