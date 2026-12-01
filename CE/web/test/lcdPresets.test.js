// lcdPresets.test.js — the LCD display's built-in presets (utils/lcdPresets.js) and the Components
// showcase's LCD panels (scripts/componentPanels.js, CE/panels/Components/LCD/): its own Motion and a
// graphic panel's Screens (phase 1), and the Screen effects that play in its cells (phase 2:
// docs/design/component-presets.md, The LCD display).
//
// The promises: six groups of settings presets under LCD, each surviving its own file; each goes on an
// LCD and nothing else, and is refused with the reason where the display cannot show it (a backlight
// effect on glass with none, a page effect with no pages, a message flash with no message); the
// library lists them after the Meter; and the five panels keep the LCD apart from every control set,
// each LCD on one of its own palettes, every caption readable.

import test from 'node:test';
import assert from 'node:assert/strict';

import { LCD_PRESETS, LCD_PRESET_GROUPS, lcdPresetId } from '../src/CE_Application/utils/lcdPresets.js';
import { applyPresetPatch, presetDoesNotFit, presetFileText, readPresetFile, lcdScreenRefuses } from '../src/CE_Application/utils/animationPresetModel.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { displayFamilies } from '../src/CE_Application/models/displayDesigns.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { LCD_PALETTES } from '../src/CE_Application/editor/LcdDisplayRenderer.svelte';
import { CHANGE_EFFECTS, PAGE_EFFECTS, POWER_EFFECTS } from '../src/CE_Application/utils/lcdEffects.js';
import { LCD_PANELS } from '../scripts/componentPanels.js';

const byId = (slug) => LCD_PRESETS.find((entry) => entry.slug === slug);
const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const lcd = (display = {}) => {
  const control = createControl('LcdDisplay');
  Object.assign(control._children.Display, display);
  return control;
};
const PAGES = [{ id: 'main', name: 'Main', lines: ['A', 'B'], zones: [] }, { id: 'two', name: 'Two', lines: ['C', 'D'], zones: [] }];
const OVERLAY = { defaultLayoutId: 'main', selectorSourceId: '', selectorMap: [], overlays: [{ id: 'msg', layoutId: 'two', sourceId: 'x', duration: 1000, dismiss: 'timer' }] };
const panelOf = (id) => LCD_PANELS.find(([panelId]) => panelId === id)[1]();
const named = (panel, name) => panel.controls.find((control) => control._children.Core.name === name);

test('the catalogue: six groups in order, every preset settings alone, under LCD, ids of its own', () => {
  assert.deepEqual(LCD_PRESET_GROUPS.map((group) => group.id), ['motion', 'screens', 'power', 'change', 'pages', 'backlight']);
  assert.deepEqual(LCD_PRESETS.map((entry) => entry.slug), [
    'marquee', 'ping-pong', 'ticker-once', 'blink', 'cursor',
    'wave', 'scanner', 'rain', 'starfield', 'spinner', 'plasma',
    'power-on', 'self-test', 'warm-up', 'boot-splash',
    'roll-digits', 'flash-field', 'type-over', 'ghosting', 'decode',
    'wipe', 'slide', 'blank', 'dissolve',
    'dim-when-idle', 'flash-on-message',
  ]);
  for (const entry of LCD_PRESETS) {
    assert.equal(entry.id, lcdPresetId(entry.slug));
    assert.equal(entry.preset.category, 'LCD');
    assert.equal(entry.preset.size, 'settings', `${entry.slug}: how its screen behaves, not an animation over it`);
    assert.deepEqual(entry.preset.animations, {});
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^Display\./, entry.slug);
    const back = readPresetFile(presetFileText(entry.preset));
    assert.deepEqual(back.preset ?? back, entry.preset, `${entry.slug} survives its own file`);
  }
});

test('Screen effects name the effect they set, one each, from the engine\'s own lists', () => {
  const effect = { power: ['Display.powerOn', POWER_EFFECTS], change: ['Display.changeEffect', CHANGE_EFFECTS], pages: ['Display.pageEffect', PAGE_EFFECTS] };
  for (const [group, [field, list]] of Object.entries(effect)) {
    const kinds = LCD_PRESETS.filter((e) => e.group === group).map((e) => e.preset.fields[field]);
    assert.deepEqual(kinds, list.slice(1), `${group}: one preset for each`);
  }
  assert.deepEqual(byId('dim-when-idle').preset.fields, { 'Display.idleDim': 10, 'Display.idleLevel': 30 });
  assert.deepEqual(byId('flash-on-message').preset.fields, { 'Display.messageFlash': true });
  // Screens turn the graphic panel on, as Lamp flash turns on a meter's lamp.
  for (const entry of LCD_PRESETS.filter((e) => e.group === 'screens')) {
    assert.deepEqual([entry.preset.fields['Display.panelType'], entry.preset.fields['Display.animMode'], entry.preset.fields['Display.animPreset']], ['graphic', 'preset', entry.slug]);
  }
});

test('a preset file keeps to the LCD\'s words and ranges: an unknown word is dropped, a number held to its range', () => {
  const read = (fields) => readPresetFile(presetFileText({ ...byId('roll-digits').preset, fields }));
  assert.match(read({ 'Display.changeEffect': 'explode' }).error ?? '', /not an animation preset/, 'nothing left: not a preset');
  assert.match(read({ 'Display.messageFlash': 'yes' }).error ?? '', /not an animation preset/);
  assert.deepEqual(read({ 'Display.idleDim': 6000 }).preset.fields, { 'Display.idleDim': 600 }, 'ten minutes at most');
  assert.deepEqual(read({ 'Display.changeEffect': 'roll', 'Display.pageEffect': 'explode' }).preset.fields, { 'Display.changeEffect': 'roll' }, 'the rest kept');
});

test('each goes on an LCD and on nothing else', () => {
  for (const entry of LCD_PRESETS) {
    const display = entry.group === 'pages' ? { layouts: PAGES } : entry.slug === 'flash-on-message' ? { layouts: PAGES, pages: OVERLAY } : {};
    const { patch, reason } = applyPresetPatch(lcd(display), entry.preset, { drawn: lcd(display) });
    assert.ok(patch, `${entry.slug}: ${reason}`);
    assert.match(presetDoesNotFit(entry.preset, createControl('Knob')), /./, `${entry.slug} is an LCD's`);
  }
});

test('refused with the reason where the display cannot show it', () => {
  const glassless = lcd({ backlightOn: false, layouts: PAGES, pages: OVERLAY });
  assert.match(lcdScreenRefuses(byId('dim-when-idle').preset, glassless), /backlight, and this display's glass has none/);
  assert.match(lcdScreenRefuses(byId('flash-on-message').preset, glassless), /backlight/);
  assert.match(applyPresetPatch(lcd(), byId('wipe').preset, { drawn: lcd() }).reason, /no pages: give it layouts/);
  assert.match(applyPresetPatch(lcd({ layouts: PAGES }), byId('flash-on-message').preset, { drawn: lcd({ layouts: PAGES }) }).reason, /an overlay page, and this display has none/);
  // Every other effect is the cells' own, and plays on any glass.
  for (const slug of ['power-on', 'roll-digits', 'decode', 'marquee']) assert.equal(lcdScreenRefuses(byId(slug).preset, glassless), '', slug);
  // Only an LCD is judged so.
  assert.equal(lcdScreenRefuses(byId('wipe').preset, createControl('Meter')), '');
});

test('the library lists them under LCD, after the Meter, by group', () => {
  assert.deepEqual(COMPONENT_PRESETS.map((entry) => entry.component), ['Knob', 'Slider', 'Button', 'Choice group', 'Meter', 'LCD', 'Keyboard', 'Pixel Display', 'Envelope', 'XY pad', 'Step Sequencer', 'Pitch and mod wheels', 'Drum Pads', 'Crossfader', 'Chord Pad and Arp', 'Note Ribbon', 'Transport', 'Matrix', 'Looper', 'Macro', 'Turing machine', 'Recorder', 'Orbit', 'Kinetic', 'Constellation', 'Timbre', 'Router', 'Phrase', 'Setlist', 'Harmoniser', 'SplitZone', 'Constraint', 'Numpad', 'Panic', 'Touch strip', 'Label', 'Combobox', 'Listbox', 'Text input', 'Number', 'Range', 'Progress bar', 'Shape', 'Tab container', 'Scroll area', 'Image', 'Group and Container']);
  const entry = COMPONENT_PRESETS.find((e) => e.component === 'LCD');
  assert.deepEqual(entry.groups.map((group) => group.label), ['Motion', 'Screens', 'Power', 'Change', 'Pages', 'Backlight']);
  assert.equal(entry.groups.reduce((n, group) => n + group.entries.length, 0), LCD_PRESETS.length);
});

test('the showcase: five panels, every LCD wearing its preset, on a palette of its own and no set\'s', () => {
  assert.deepEqual(LCD_PANELS.map(([id]) => id), ['lcd-motion', 'lcd-screens', 'lcd-power', 'lcd-change', 'lcd-pages']);
  const groups = { 'lcd-motion': ['motion'], 'lcd-screens': ['screens'], 'lcd-power': ['power', 'backlight'], 'lcd-change': ['change'], 'lcd-pages': ['pages'] };
  // The panels are Graphite, the factory look, which designs no display: no set's glass reaches them.
  assert.equal(displayFamilies(getControlSet('graphite')), null);
  for (const [id, make] of LCD_PANELS) {
    const panel = make();
    assert.equal(panel.controlSet.id, 'graphite', id);
    assert.deepEqual(panel.animationPresets ?? [], [], `${id}: settings leave nothing to carry`);
    const screens = panel.controls.filter((c) => c._children.Core.controlType === 'LcdDisplay');
    const entries = LCD_PRESETS.filter((e) => groups[id].includes(e.group));
    assert.deepEqual(screens.map((c) => c._children.Core.name), entries.map((e) => pascal(e.slug)), id);
    const set = getControlSet('graphite');
    const palettes = new Set();
    for (const entry of entries) {
      const control = named(panel, pascal(entry.slug));
      const display = control._children.Display;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(display[path.slice('Display.'.length)], value, `${entry.slug}: ${path}`);
      const palette = LCD_PALETTES[display.palette];
      assert.ok(palette, `${entry.slug}: one of the LCD's own palettes`);
      palettes.add(display.palette);
      const drawn = resolveControlForSet(control, set)._children.Display;
      assert.deepEqual([drawn.litColour, drawn.unlitColour, drawn.screenColour, drawn.backlightColour], [palette.lit, palette.unlit, palette.screen, palette.backlight], `${entry.slug}: its colours written on it, not a set's`);
    }
    assert.ok(palettes.size >= Math.min(3, entries.length), `${id}: palettes vary`);
  }
});

test('what each panel gives its screens to do: something to read, to change, to page and to light', () => {
  const power = panelOf('lcd-power');
  assert.equal(named(power, 'WarmUp')._children.Display.panelType, 'segment', 'a VFD warms');
  assert.equal(named(power, 'BootSplash')._children.Display.splashText, 'CE-1|VERSION 2.0');
  assert.equal(named(power, 'DimWhenIdle')._children.Display.valueSourceId, named(power, 'Level')._children.Core.id, 'a knob to wake it');
  const message = named(power, 'FlashOnMessage')._children.Display;
  assert.deepEqual(message.pages.overlays.map((o) => [o.layoutId, o.sourceId]), [['saved', named(power, 'Save')._children.Core.id]], 'SAVE brings the message up');
  assert.equal(named(power, 'Save')._children.Core.controlType, 'MomentaryButton');
  const change = panelOf('lcd-change');
  for (const entry of LCD_PRESETS.filter((e) => e.group === 'change')) {
    const knob = named(change, `${pascal(entry.slug)}Knob`);
    assert.equal(named(change, pascal(entry.slug))._children.Display.valueSourceId, knob._children.Core.id, entry.slug);
    assert.ok(change.scripts[0].source.includes(`"${pascal(entry.slug)}Knob"`), `the script turns ${entry.slug}'s knob`);
  }
  const pages = panelOf('lcd-pages');
  for (const entry of LCD_PRESETS.filter((e) => e.group === 'pages')) {
    const display = named(pages, pascal(entry.slug))._children.Display;
    assert.deepEqual(display.layouts.map((layout) => layout.id), ['main', 'osc', 'filter']);
    assert.deepEqual(display.layouts.map((layout) => layout.zones[0].press.layout), ['osc', 'filter', 'main'], 'a soft key to the next page');
  }
  assert.match(pages.scripts[0].source, /ce\.components\.lcd\.layout\(name, page\[name\]\)/);
  for (const entry of LCD_PRESETS.filter((e) => e.group === 'screens')) {
    assert.deepEqual(named(panelOf('lcd-screens'), pascal(entry.slug))._children.Display.lines, ['', ''], `${entry.slug}: the layer plays alone`);
  }
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => {
  const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x);
  return (hi + 0.05) / (lo + 0.05);
};

test('every caption on an LCD panel reads at 4.5:1 on the panel, and every screen\'s words on its glass', () => {
  let captions = 0;
  for (const [id, make] of LCD_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
    for (const screen of panel.controls.filter((c) => c._children.Core.controlType === 'LcdDisplay')) {
      const { litColour, screenColour } = screen._children.Display;
      assert.ok(contrast(litColour, screenColour) >= 4.5, `${id} ${screen._children.Core.name}: its words on its glass`);
    }
  }
  assert.ok(captions >= 26 * 3, `${captions} captions`);
});
