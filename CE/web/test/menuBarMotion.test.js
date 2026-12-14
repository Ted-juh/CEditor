// The Menu Bar's motion as numbers (utils/menuBarMotion.js; docs/design/component-presets.md, The Menu Bar),
// its presets and showcase (utils/menuBarPresets.js, scripts/componentPanels.js).
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

import {
  MENU_BAR_DEMOS, menuBarMotionOf, menuBarMoves, flashAt, rippleAt, lineUnder, tourTitle, demoPlays,
  TOUR_MS, DEMO_RESUME_MS, FLASH_MS, LINE,
} from '../src/CE_Application/utils/menuBarMotion.js';
import { MENU_BAR_PRESETS, MENU_BAR_PRESET_GROUPS } from '../src/CE_Application/utils/menuBarPresets.js';
import { COMPONENT_PRESETS, presetComponentOf } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, menuBarRefuses, presetFileText, presetLink, readPresetFile, presetRefusal } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { starterBarRows } from '../src/CE_Application/utils/menuBarModel.js';
import { MOTION_SOURCES, motionDrawn, withMotionSources } from '../src/CE_Application/utils/motionSources.js';
import { COMPONENT_MOTION } from '../src/CE_Application/models/componentMotion.js';
import { MENU_BAR_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => MENU_BAR_PRESETS.find((e) => e.slug === slug);
const bar = (fields = {}) => {
  const c = createControl('MenuBar');
  Object.assign(c._children.MenuBar, { rows: starterBarRows() }, fields);
  return c;
};
const read = (path) => readFileSync(new URL(`../src/CE_Application/${path}`, import.meta.url), 'utf8');

test('every setting is off by default, and a bar at its defaults draws as it always has', () => {
  assert.deepEqual(MENU_BAR_DEMOS, ['off', 'tour']);
  assert.equal(menuBarMoves(menuBarMotionOf(SECTION_DEFAULTS.MenuBar)), false);
  assert.equal(menuBarMoves(menuBarMotionOf({ titleRipple: true })), true);
  assert.equal(menuBarMotionOf({ demo: 'shuffle' }).demo, 'off', 'an unknown Demo is none');
  assert.equal(menuBarMotionOf({ indicator: 'yes' }).indicator, false, 'only true turns a switch on');
});

test('the motion is a source Preview hands the Demo permission to, and the inspector edits it on the Menu bar tab', () => {
  const source = MOTION_SOURCES.find((entry) => entry.section === 'MenuBar');
  assert.ok(source);
  assert.equal(source.carries(bar()), true);
  assert.equal(source.carries(createControl('TabContainer')), false);
  const moving = bar({ demo: 'tour' });
  assert.equal(withMotionSources(moving, null, false).control._children.MenuBar.__testSignals, false, 'never in a plug-in');
  assert.equal(withMotionSources(bar(), null, false), null, 'a still bar is handed on as it came');
  assert.deepEqual(motionDrawn('MenuBar', moving._children.MenuBar, true).live, true);
  assert.deepEqual(motionDrawn('MenuBar', moving._children.MenuBar, false).live, false, 'never on the editor\'s canvas');
  const entry = COMPONENT_MOTION.find((e) => e.section === 'MenuBar');
  assert.equal(entry.tab, 'menubar');
  assert.deepEqual(entry.groups[0].fields.map((field) => field.key), ['indicator', 'titleFlash', 'titleRipple', 'demo']);
});

test('a flash and a ring fade from a menu opening and are gone after; the line sits under the title, inset', () => {
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.equal(flashAt(-5), 0, 'none before any menu opened');
  assert.ok(rippleAt(600).grow > rippleAt(100).grow && rippleAt(600).a < rippleAt(100).a, 'a ring grows as it fades');
  assert.equal(rippleAt(5000), null);
  assert.deepEqual(lineUnder({ x: 10, y: 2, w: 60, h: 24 }), { x: 14, y: 2 + 24 - LINE - 1, w: 52, h: LINE });
  assert.equal(lineUnder({ x: 0, y: 0, w: 10, h: 20 }).w, 8, 'a narrow title keeps most of its width');
});

test('Tour: the first title for a while, then each after it in turn; a hand holds it two seconds', () => {
  const ids = ['file', 'edit', 'help'];
  assert.equal(tourTitle(0, ids), 'file');
  assert.equal(tourTitle(TOUR_MS + 1, ids), 'edit');
  assert.equal(tourTitle(3 * TOUR_MS + 1, ids), 'file', 'round again');
  assert.equal(tourTitle(TOUR_MS, []), '', 'no titles: nothing lit');
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000, -1, true), false, 'not while a hand is on it');
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
});

test('the canvas lights the Demo\'s title through the renderer and draws the motion over the bar', () => {
  const canvas = read('editor/CanvasControl.svelte');
  assert.match(canvas, /lit=\{\(menuBarLive && menuBarDemoLit\) \|\| \(previewMenuBar\?\.lit \?\? ''\)\}/, 'the Demo\'s title is drawn lit');
  assert.match(canvas, /\{#if menuBarLive\}\s*<MenuBarMotion/);
  assert.match(canvas, /demoAllowed=\{menuBarSection\?\.__testSignals !== false\}/, 'its Demo in Preview only');
  const overlay = read('editor/MenuBarMotion.svelte');
  assert.match(overlay, /data-menubar-item/, 'a title is found where the browser laid it out');
  assert.doesNotMatch(overlay, /openBarMenu|scriptMenu/, 'the overlay opens nothing');
});

test('the catalogue: three groups, 9 presets under Menu Bar after the Group and Container; files keep its words and switches', () => {
  assert.deepEqual(MENU_BAR_PRESET_GROUPS.map((g) => g.id), ['attention', 'title', 'demo']);
  assert.equal(MENU_BAR_PRESETS.length, 9);
  for (const entry of MENU_BAR_PRESETS) {
    assert.equal(entry.id, `ce:menu-bar:${entry.slug}`);
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, entry.slug);
    assert.ok(entry.what.length <= 60, entry.slug);
  }
  assert.deepEqual(COMPONENT_PRESETS.slice(-3, -1).map((c) => c.component), ['Group and Container', 'Menu Bar']);
  assert.equal(presetComponentOf(bar()), 'Menu Bar');
  const cleaned = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(cleaned({ 'MenuBar.demo': 'tour', 'MenuBar.titleFlash': true, 'MenuBar.indicator': 1, 'MenuBar.rows': [] }).fields,
    { 'MenuBar.demo': 'tour', 'MenuBar.titleFlash': true }, 'never the rows themselves');
  assert.deepEqual(cleaned({ 'MenuBar.demo': 'spin', 'MenuBar.titleFlash': true }).fields, { 'MenuBar.titleFlash': true }, 'an unknown Demo is dropped');
});

test('refused with the reason: anything on a bar with no title; the Tour with one; the line where the lit title is underlined', () => {
  const none = bar({ rows: [] });
  for (const entry of MENU_BAR_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.match(menuBarRefuses(entry.preset, none), /has none that can be picked: add a title/, entry.slug);
    assert.equal(menuBarRefuses(entry.preset, bar()), '', entry.slug);
  }
  for (const entry of MENU_BAR_PRESETS.filter((e) => e.group === 'attention')) assert.equal(menuBarRefuses(entry.preset, none), '', entry.slug);
  const one = bar({ rows: [{ id: 'only', label: 'Only' }, { id: 'off', label: 'Off', enabled: false }] });
  assert.match(menuBarRefuses(byId('tour').preset, one), /has one that can be picked/);
  for (const slug of ['slide', 'flash', 'ring']) assert.equal(menuBarRefuses(byId(slug).preset, one), '', slug);
  const underlined = bar({ titleStyle: 'underline' });
  assert.match(menuBarRefuses(byId('slide').preset, underlined), /already underlines it: pick another Lit title/);
  for (const slug of ['flash', 'ring', 'tour']) assert.equal(menuBarRefuses(byId(slug).preset, underlined), '', slug);
  assert.match(presetRefusal(bar(), byId('slide').preset, { drawn: underlined }), /already underlines it/, 'the library says so');
  assert.equal(applyPresetPatch(createControl('Label'), byId('ring').preset).patch, null, 'nor on a Label');
  const applied = applyPresetPatch(bar(), byId('flash').preset).patch;
  assert.ok(applied, 'it goes on a bar');
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('the showcase: three panels in three sets, every preset worn, a bar of four titles each, every caption legible', () => {
  const sets = MENU_BAR_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 3, sets.join(', '));
  let worn = 0;
  let captions = 0;
  for (const [id, make] of MENU_BAR_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('menu-bar-'.length);
    for (const entry of MENU_BAR_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const section = control._children.MenuBar;
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(section[path.slice('MenuBar.'.length)], value, entry.slug);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation}`);
      }
      assert.equal(menuBarRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} in ${set.id}`);
      assert.equal(section.demo, group === 'attention' ? 'off' : 'tour', `${entry.slug}: lit in turn by a Demo, but for Attention`);
      const titles = section.rows.filter((row) => !row.parent && !row.separator).map((row) => row.label);
      assert.deepEqual(titles, ['Patch', 'MIDI', 'View', 'Help'], entry.slug);
      assert.ok(section.rows.every((row) => row.separator || row.action === 'none'), `${entry.slug}: no row runs anything`);
      worn += 1;
    }
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}`);
      captions += 1;
    }
  }
  assert.equal(worn, 9);
  assert.equal(captions, 9 * 3 + 2 * 3);
});
