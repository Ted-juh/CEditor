// The Scroll area's motion as numbers (utils/scrollMotion.js; docs/design/component-presets.md, The Scroll
// area), its presets and showcase (utils/scrollPresets.js, scripts/componentPanels.js).
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  SCROLL_DEMOS, scrollMotionOf, scrollMoves, glideStep, bounceAt, litAt, scrollPercent, edgesWithMore, fadeMask,
  browseStops, browseAt, driftAt, demoPlays, BOUNCE_MS, BOUNCE_PX, LIT_MS, BROWSE_STEP_MS, DRIFT_MS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/scrollMotion.js';
import { SCROLL_PRESETS, SCROLL_PRESET_GROUPS } from '../src/CE_Application/utils/scrollPresets.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, scrollRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { scrollGeometry, maxScroll } from '../src/CE_Application/utils/scrollAreaLayout.js';
import { SCROLL_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { getChildControls } from '../src/CE_Application/utils/containment.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => SCROLL_PRESETS.find((e) => e.slug === slug);
/** A scroll area `h` high holding one child `reach` down: more than fits once `reach` passes `h`. */
const area = (reach = 400, fields = {}, h = 120) => {
  const c = createControl('ScrollArea', { Transform: { x: 0, y: 0, width: 200, height: h } });
  Object.assign(c._children.ScrollArea, fields);
  const child = createControl('Label', { Transform: { x: 0, y: 0, width: 150, height: reach } });
  child._children.Core.id = 'kid';
  c._children.Children._children = { kid: child };
  return c;
};

test('every setting is off by default, and an area at its defaults draws as it always has', () => {
  assert.deepEqual(SCROLL_DEMOS, ['off', 'browse', 'drift']);
  assert.equal(scrollMoves(scrollMotionOf(SECTION_DEFAULTS.ScrollArea)), false);
  assert.equal(scrollMoves(scrollMotionOf({ edgeFade: true })), true);
  assert.equal(scrollMotionOf({ demo: 'spin' }).demo, 'off');
});

test('the glide closes on where it is going and arrives; the spring gives and comes back', () => {
  let at = 0;
  for (let i = 0; i < 4; i += 1) at = glideStep(at, 100, 16);
  assert.ok(at > 40 && at < 100, `${at}`);
  for (let i = 0; i < 60; i += 1) at = glideStep(at, 100, 16);
  assert.equal(at, 100, 'there, exactly');
  assert.equal(bounceAt(0, 1), 0);
  assert.ok(Math.abs(bounceAt(90, 1) - BOUNCE_PX) < 0.01, 'furthest a little in');
  assert.ok(bounceAt(90, -1) < 0, 'toward the end pushed on');
  assert.ok(Math.abs(bounceAt(BOUNCE_MS - 1, 1)) < 1.5 && bounceAt(BOUNCE_MS, 1) === 0, 'and back');
});

test('the light and the readout full, then fading; how far as words', () => {
  assert.equal(litAt(0), 1);
  assert.equal(litAt(LIT_MS * 0.3), 1);
  assert.ok(litAt(LIT_MS * 0.8) > 0 && litAt(LIT_MS * 0.8) < 1);
  assert.equal(litAt(LIT_MS), 0);
  assert.equal(litAt(-1), 0, 'nothing before it ever moved');
  assert.equal(scrollPercent(50, 0, 200), '25%');
  assert.equal(scrollPercent(0, 0, 0), '0%', 'nothing to scroll');
});

test('the fade only at an edge with more past it', () => {
  const lo = { x: 0, y: 0 };
  const hi = { x: 0, y: 300 };
  assert.deepEqual(edgesWithMore({ x: 0, y: 0 }, lo, hi), { top: false, bottom: true, left: false, right: false });
  assert.deepEqual(edgesWithMore({ x: 0, y: 150 }, lo, hi), { top: true, bottom: true, left: false, right: false });
  assert.match(fadeMask({ top: false, bottom: true }), /^linear-gradient\(to bottom, black 0px, black 22px, black calc\(100% - 22px\), transparent 100%\)$/);
  assert.equal(fadeMask({ top: false, bottom: false, left: false, right: false }), '');
});

test('Browse: a view at a time down and back, as a page key would; Drift: end to end from where it was', () => {
  const stops = browseStops(0, 280, 120);
  assert.deepEqual(stops, [0, 96, 192, 280]);
  assert.equal(browseAt(0, stops, 0), 0);
  assert.equal(browseAt(BROWSE_STEP_MS + 1, stops, 0), 96);
  assert.equal(browseAt(3 * BROWSE_STEP_MS + 1, stops, 0), 280);
  assert.equal(browseAt(4 * BROWSE_STEP_MS + 1, stops, 0), 192, 'and back up');
  assert.equal(browseAt(6 * BROWSE_STEP_MS + 1, stops, 0), 0, 'round again');
  assert.equal(browseAt(0, stops, 200), 192, 'from the stop nearest where it was');
  assert.deepEqual(browseStops(0, 0, 120), [0], 'all of it fits');
  assert.ok(Math.abs(driftAt(0, 0, 200, 50) - 50) < 0.01, 'from where it was');
  assert.ok(Math.abs(driftAt(DRIFT_MS, 0, 200, 50) - 50) < 0.01, 'round once');
  const path = Array.from({ length: 40 }, (_, i) => driftAt((i * DRIFT_MS) / 40, 0, 200, 0));
  assert.ok(Math.min(...path) >= -0.01 && Math.max(...path) > 195, 'end to end, never past');
  assert.equal(demoPlays(1000, -1, true), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});

test('the catalogue: four groups, 13 presets under Scroll area after the Tab container; files keep its words and switches', () => {
  assert.deepEqual(SCROLL_PRESET_GROUPS.map((g) => g.id), ['attention', 'content', 'bar', 'demo']);
  assert.equal(SCROLL_PRESETS.length, 13);
  for (const entry of SCROLL_PRESETS) {
    assert.equal(entry.id, `ce:scroll-area:${entry.slug}`);
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, entry.slug);
    assert.ok(entry.what.length <= 60, entry.slug);
  }
  const at = COMPONENT_PRESETS.findIndex((c) => c.component === 'Tab container');
  assert.deepEqual(COMPONENT_PRESETS.slice(at, at + 2).map((c) => c.component), ['Tab container', 'Scroll area']);
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.deepEqual(read({ 'ScrollArea.demo': 'drift', 'ScrollArea.glide': true, 'ScrollArea.hint': 'yes', 'ScrollArea.scrollY': 40 }).fields,
    { 'ScrollArea.demo': 'drift', 'ScrollArea.glide': true }, 'never the position itself');
});

test('refused with the reason: anything but Attention where all of it fits; the light with no scrollbar', () => {
  const fits = area(80);
  assert.equal(scrollGeometry(200, 120, fits).showY, false);
  for (const entry of SCROLL_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.match(scrollRefuses(entry.preset, fits), /all of this one's fits: put something past its edge/, entry.slug);
    assert.equal(scrollRefuses(entry.preset, area()), '', entry.slug);
  }
  for (const entry of SCROLL_PRESETS.filter((e) => e.group === 'attention')) assert.equal(scrollRefuses(entry.preset, fits), '', entry.slug);
  assert.match(scrollRefuses(byId('fade').preset, area(400, { direction: 'horizontal' })), /fits/, 'along the way it scrolls');
  assert.match(scrollRefuses(byId('light').preset, area(400, { scrollbarSize: 0 })), /draws none: turn up Scrollbar/);
  assert.equal(scrollRefuses(byId('readout').preset, area(400, { scrollbarSize: 0 })), '');
  assert.equal(applyPresetPatch(createControl('Label'), byId('glide').preset).patch, null, 'nor on a Label');
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('the showcase: four panels in four sets, every preset worn, each a list longer than it is tall, every caption legible', () => {
  const sets = SCROLL_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 4, sets.join(', '));
  let worn = 0;
  let captions = 0;
  for (const [id, make] of SCROLL_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('scroll-area-'.length);
    for (const entry of SCROLL_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const sa = control._children.ScrollArea;
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(sa[path.slice('ScrollArea.'.length)], value, entry.slug);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation}`);
      }
      assert.equal(scrollRefuses(entry.preset, resolveControlForSet(control, set)), '', entry.slug);
      const t = control._children.Transform;
      assert.ok(maxScroll(t.width, t.height, control).y > t.height, `${entry.slug}: more than a view past the edge`);
      assert.equal(getChildControls(control).length, 12);
      assert.ok(getChildControls(control).every((child) => !(child._children.DeviceBindings?.bindings ?? []).length), `${entry.slug}: nothing bound`);
      const browsed = group === 'content' || (group === 'bar' && entry.slug !== 'hint');
      assert.equal(sa.demo, group === 'demo' ? entry.slug : browsed ? 'browse' : 'off', entry.slug);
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
