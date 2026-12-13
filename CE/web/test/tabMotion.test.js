// The Tab container's motion as numbers (utils/tabMotion.js; docs/design/component-presets.md, The Tab
// container), its presets and showcase (utils/tabPresets.js, scripts/componentPanels.js).
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  TAB_DEMOS, tabMotionOf, tabMoves, flashAt, rippleAt, thrownAt, pageDirection, slideFrom, indicatorRect, tourPage, demoPlays,
  TOUR_MS, DEMO_RESUME_MS, FLASH_MS, INDICATOR,
} from '../src/CE_Application/utils/tabMotion.js';
import { TAB_PRESETS, TAB_PRESET_GROUPS } from '../src/CE_Application/utils/tabPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, tabRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { tabGeometry, tabRect, childPageId } from '../src/CE_Application/utils/tabContainerLayout.js';
import { TAB_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { getChildControls } from '../src/CE_Application/utils/containment.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => TAB_PRESETS.find((e) => e.slug === slug);
const tabs = (fields = {}) => { const c = createControl('TabContainer'); Object.assign(c._children.TabContainer, fields); return c; };

test('every setting is off by default, and a container at its defaults draws as it always has', () => {
  assert.deepEqual(TAB_DEMOS, ['off', 'tour']);
  assert.equal(tabMoves(tabMotionOf(SECTION_DEFAULTS.TabContainer)), false);
  assert.equal(tabMoves(tabMotionOf({ pageDots: true })), true);
  assert.equal(tabMotionOf({ demo: 'shuffle' }).demo, 'off', 'an unknown Demo is none');
});

test('a flash, a ring and a name fade from a page change and are gone after', () => {
  assert.equal(flashAt(0), 1);
  assert.ok(flashAt(FLASH_MS / 2) > 0 && flashAt(FLASH_MS / 2) < 0.5);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.equal(flashAt(-5), 0, 'none before any change');
  assert.ok(rippleAt(600).grow > rippleAt(100).grow && rippleAt(600).a < rippleAt(100).a, 'a ring grows as it fades');
  assert.equal(rippleAt(5000), null);
  assert.ok(thrownAt(800).dy < thrownAt(100).dy, 'the name rises');
  assert.equal(thrownAt(5000), null);
});

test('the page comes in from the side it went, along the strip', () => {
  assert.equal(pageDirection(0, 2), 1);
  assert.equal(pageDirection(2, 0), -1);
  assert.equal(pageDirection(1, 1), 0);
  assert.deepEqual(slideFrom(1, false, 220, 100), { x: 44, y: 0 }, 'pages side by side under a strip along the top: from the right');
  assert.deepEqual(slideFrom(-1, false, 400, 100), { x: -48, y: 0 }, 'from the left, no further than 48');
  assert.deepEqual(slideFrom(1, true, 220, 30), { x: 0, y: 12 }, 'stacked beside one down a side: from below, no less than 12');
});

test('the bar sits along the side of the tab facing the page, inset from its ends', () => {
  const r = { x: 10, y: 0, w: 80, h: 24 };
  assert.deepEqual(indicatorRect(r, 'top'), { x: 16, y: 24 - INDICATOR - 1, w: 68, h: INDICATOR });
  assert.deepEqual(indicatorRect(r, 'bottom'), { x: 16, y: 1, w: 68, h: INDICATOR });
  const v = { x: 0, y: 30, w: 26, h: 60 };
  assert.equal(indicatorRect(v, 'left').x, 26 - INDICATOR - 1);
  assert.equal(indicatorRect(v, 'right').x, 1);
  const c = tabs({ pages: [{ id: 'a' }, { id: 'b' }, { id: 'c' }] });
  const geom = tabGeometry(300, 200, c);
  assert.equal(indicatorRect(tabRect(geom, 2, 3), geom.edge).x, 200 + 6, 'under the third of three tabs');
});

test('Tour: the page it started on for a while, then each after it in turn; a hand holds it two seconds', () => {
  assert.equal(tourPage(0, 1, 3), 1);
  assert.equal(tourPage(TOUR_MS + 1, 1, 3), 2);
  assert.equal(tourPage(2 * TOUR_MS + 1, 1, 3), 0, 'round again');
  assert.equal(tourPage(TOUR_MS * 7, 0, 1), 0, 'one page: nowhere to go');
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000, -1, true), false, 'not while a hand is on it');
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});

test('the catalogue: four groups, 13 presets under Tab container after the Shape; files keep its words and switches', () => {
  assert.deepEqual(TAB_PRESET_GROUPS.map((g) => g.id), ['attention', 'strip', 'page', 'demo']);
  assert.equal(TAB_PRESETS.length, 13);
  for (const entry of TAB_PRESETS) {
    assert.equal(entry.id, `ce:tab-container:${entry.slug}`);
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, entry.slug);
    assert.ok(entry.what.length <= 60, entry.slug);
  }
  const at = COMPONENT_PRESETS.findIndex((c) => c.component === 'Shape');
  assert.deepEqual(COMPONENT_PRESETS.slice(at, at + 2).map((c) => c.component), ['Shape', 'Tab container']);
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'TabContainer.demo': 'tour', 'TabContainer.pageDots': true, 'TabContainer.indicator': 1, 'TabContainer.pageIndex': 2 }).fields,
    { 'TabContainer.demo': 'tour', 'TabContainer.pageDots': true }, 'never the page itself');
});

test('refused with the reason: anything with one page; the strip\'s with the strip hidden; the bar on a cycling button', () => {
  const one = tabs({ pages: [{ id: 'p0', label: 'Only' }] });
  for (const entry of TAB_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.match(tabRefuses(entry.preset, one), /has one page: add a page/, entry.slug);
    assert.equal(tabRefuses(entry.preset, tabs()), '', entry.slug);
  }
  for (const entry of TAB_PRESETS.filter((e) => e.group === 'attention')) assert.equal(tabRefuses(entry.preset, one), '', entry.slug);
  const hidden = tabs({ showStrip: false });
  for (const slug of ['slide', 'flash', 'ring']) assert.match(tabRefuses(byId(slug).preset, hidden), /turn on Tab strip/, slug);
  for (const slug of ['slide-in', 'fade-in', 'name', 'dots', 'tour']) assert.equal(tabRefuses(byId(slug).preset, hidden), '', `${slug}: a page set switched by a footswitch still changes`);
  assert.match(tabRefuses(byId('slide').preset, tabs({ appearance: 'buttons', cycleButton: true })), /one button that steps/);
  assert.equal(tabRefuses(byId('flash').preset, tabs({ appearance: 'buttons', cycleButton: true })), '');
  assert.equal(applyPresetPatch(createControl('Label'), byId('dots').preset).patch, null, 'nor on a Label');
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('the showcase: four panels in four sets, every preset worn, three pages each with their own controls, every caption legible', () => {
  const sets = TAB_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  let captions = 0;
  for (const [id, make] of TAB_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('tab-container-'.length);
    for (const entry of TAB_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const tc = control._children.TabContainer;
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(tc[path.slice('TabContainer.'.length)], value, entry.slug);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation}`);
      }
      assert.equal(tabRefuses(entry.preset, resolveControlForSet(control, set)), '', entry.slug);
      assert.equal(tc.demo, group === 'attention' ? 'off' : 'tour', `${entry.slug}: paged by a Demo, but for Attention`);
      // Three pages, each with controls of its own on it, none bound: a hand on them sends nothing.
      const kids = getChildControls(control);
      const pages = kids.map((child) => childPageId(child, control));
      assert.deepEqual([...new Set(pages)], ['osc', 'filter', 'amp'], entry.slug);
      assert.ok(kids.every((child) => !(child._children.DeviceBindings?.bindings ?? []).length), `${entry.slug}: nothing bound`);
      worn += 1;
    }
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}`);
      captions += 1;
    }
  }
  assert.equal(worn, 13);
  assert.equal(captions, 13 * 3 + 2 * 4);
});
