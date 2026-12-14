// The Curve Display's motion as numbers (utils/curveMotion.js; docs/design/component-presets.md, The Curve
// Display), its presets and showcase (utils/curvePresets.js, scripts/componentPanels.js): the demos, the
// curve's and the dot's fades, the catalogue, what a file of one keeps, the refusals, and the seven panels.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  CURVE_DEMOS, CURVE_DEMO_MODE, CURVE_SWITCHES, CURVE_FILTER_SWITCHES, CURVE_EQ_SWITCHES, CURVE_WAVE_SWITCHES,
  curveMotionOf, curveMoves, curveDemoFor, demoRuns, demoSweep, demoTour, demoShape, drawnOn, curveYAt,
  sampleCurveYs, mixCurveYs, morphProgress, ghostOpacity, glowAt, curveShapeKey, growScale, rippleAt, thrownAt,
  tickAt, crossedFlat, stopBands, scrollPhase, scanPhase, breathAt,
  DRAW_ON_MS, GHOST_HOLD_MS, GHOST_FADE_MS, GLOW_MS, RIPPLE_MS, THROW_MS, TICK_MS, BREATH_MS, SCROLL_MS, SCAN_MS,
  DEMO_RESUME_MS, TOUR_BAND_MS, TOUR_REST_MS, CYCLE_SHAPE_MS, MORPH_MAX_MS,
} from '../src/CE_Application/utils/curveMotion.js';
import { CURVE_WAVE_SHAPES } from '../src/CE_Application/utils/curveLayout.js';
import { CURVE_PRESETS, CURVE_PRESET_GROUPS } from '../src/CE_Application/utils/curvePresets.js';
import { COMPONENT_PRESETS, presetComponentOf } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, curveRefuses, presetFileText, presetLink, readPresetFile } from '../src/CE_Application/utils/animationPresetModel.js';
import { cleanPreset } from '../src/CE_Application/utils/animationPresetFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { COMPONENT_MOTION } from '../src/CE_Application/models/componentMotion.js';
import { CURVE_MOTION_FIELDS } from '../src/CE_Application/models/inspectorFieldSets.js';
import { CURVE_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { COMPONENT_ORDER } from './support/componentOrder.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());
const byId = (slug) => CURVE_PRESETS.find((e) => e.slug === slug);
const display = (fields = {}) => {
  const control = createControl('CurveDisplay');
  Object.assign(control._children.Curve, fields);
  return control;
};

test('at its defaults nothing moves; every switch and the demo are read, and nothing else', () => {
  const still = curveMotionOf(SECTION_DEFAULTS.Curve);
  assert.equal(curveMoves(still), false);
  assert.equal(still.demo, 'off');
  assert.equal(still.morphMs, 0);
  for (const key of CURVE_SWITCHES) {
    assert.equal(SECTION_DEFAULTS.Curve[key], false, `${key} is off by default`);
    assert.equal(curveMoves(curveMotionOf({ [key]: true })), true, key);
    assert.equal(curveMotionOf({ [key]: 1 })[key], false, `${key}: only true turns it on`);
  }
  assert.equal(CURVE_SWITCHES.length, 16);
  assert.equal(curveMotionOf({ demo: 'scratch' }).demo, 'off');
  assert.equal(curveMotionOf({ morphMs: 99999 }).morphMs, MORPH_MAX_MS);
  assert.equal(curveMoves(curveMotionOf({ morphMs: 200 })), true);
  assert.deepEqual(CURVE_DEMOS, ['off', 'sweep', 'tour', 'cycle']);
});

test('the inspector offers every setting once, each mode\'s own only in that mode, under the Curve tab', () => {
  const keys = CURVE_MOTION_FIELDS.map((field) => field.key);
  assert.deepEqual([...keys].sort(), [...CURVE_SWITCHES, 'demo', 'morphMs'].sort());
  const shownIn = (mode) => CURVE_MOTION_FIELDS.filter((field) => !field.when || field.when({ mode })).map((field) => field.key);
  for (const key of CURVE_FILTER_SWITCHES) { assert.ok(shownIn('filter').includes(key)); assert.ok(!shownIn('eq').includes(key), key); }
  for (const key of CURVE_EQ_SWITCHES) { assert.ok(shownIn('eq').includes(key)); assert.ok(!shownIn('wave').includes(key), key); }
  for (const key of CURVE_WAVE_SWITCHES) { assert.ok(shownIn('wave').includes(key)); assert.ok(!shownIn('filter').includes(key), key); }
  const entry = COMPONENT_MOTION.find((e) => e.section === 'Curve');
  assert.deepEqual(entry.types, ['CurveDisplay']);
  assert.equal(entry.tab, 'curve');
});

test('a Demo moves the one mode it is for, stops for a hand, and carries on a while after', () => {
  assert.deepEqual(CURVE_DEMO_MODE, { sweep: 'filter', tour: 'eq', cycle: 'wave' });
  assert.equal(curveDemoFor(curveMotionOf({ demo: 'sweep' }), { mode: 'filter' }), 'sweep');
  assert.equal(curveDemoFor(curveMotionOf({ demo: 'sweep' }), { mode: 'eq' }), 'off', 'a sweep moves no equaliser');
  assert.equal(curveDemoFor(curveMotionOf({ demo: 'tour' }), { mode: 'eq' }), 'tour');
  assert.equal(curveDemoFor(curveMotionOf({ demo: 'cycle' }), { mode: 'wave' }), 'cycle');
  assert.equal(curveDemoFor(curveMotionOf({ demo: 'cycle' }), {}), 'off', 'a display with no mode draws a filter');
  assert.equal(demoRuns(5000), true);
  assert.equal(demoRuns(5000, { held: true }), false);
  assert.equal(demoRuns(5000, { releasedAt: 5000 - DEMO_RESUME_MS + 1 }), false);
  assert.equal(demoRuns(5000, { releasedAt: 5000 - DEMO_RESUME_MS }), true);
});

test('the sweep stays on the plot and goes somewhere; the tour takes each band through flat; the cycle shows every shape', () => {
  const cutoffs = [], resonances = [];
  for (let t = 0; t < 13000; t += 50) {
    const at = demoSweep(t);
    assert.ok(at.cutoff >= 0 && at.cutoff <= 1 && at.resonance >= 0 && at.resonance <= 1);
    cutoffs.push(at.cutoff); resonances.push(at.resonance);
  }
  assert.ok(Math.max(...cutoffs) - Math.min(...cutoffs) > 0.6, 'most of the way across');
  assert.ok(Math.max(...resonances) - Math.min(...resonances) > 0.5);
  assert.deepEqual(demoSweep(0), demoSweep(-50), 'time before it began is its beginning');

  const step = TOUR_BAND_MS + TOUR_REST_MS;
  assert.deepEqual(demoTour(0, 0), { band: -1, gain: 0.5 }, 'no bands, no band in hand');
  for (let band = 0; band < 4; band += 1) {
    const gains = [];
    for (let t = band * step; t < band * step + TOUR_BAND_MS; t += 20) {
      const at = demoTour(t, 4);
      assert.equal(at.band, band);
      gains.push(at.gain);
    }
    assert.ok(Math.max(...gains) > 0.8 && Math.min(...gains) < 0.2, `band ${band} lifted and dropped`);
    assert.ok(gains.some((gain, i) => i > 0 && crossedFlat(gains[i - 1], gain)), `band ${band} crosses flat`);
    assert.equal(demoTour(band * step + TOUR_BAND_MS + 10, 4).band, -1, 'let go between two');
  }
  assert.equal(demoTour(4 * step, 4).band, 0, 'and round again');
  assert.ok(Math.abs(demoTour(TOUR_BAND_MS / 4, 4, 0.7).gain - 1) < 1e-9, 'from where the band rests, kept on the plot');

  assert.deepEqual(CURVE_WAVE_SHAPES.map((_, i) => demoShape(i * CYCLE_SHAPE_MS)), CURVE_WAVE_SHAPES);
  assert.equal(demoShape(CURVE_WAVE_SHAPES.length * CYCLE_SHAPE_MS), CURVE_WAVE_SHAPES[0]);
});

test('the curve: drawn on once, morphed between two shapes, the old one a ghost, lit as it changes', () => {
  assert.equal(drawnOn(0), 0);
  assert.equal(drawnOn(DRAW_ON_MS), 1);
  assert.equal(drawnOn(DRAW_ON_MS * 5), 1);
  assert.ok(drawnOn(DRAW_ON_MS / 2) > 0.5, 'eased out: most of it early');

  const ramp = [{ x: 10, y: 100 }, { x: 110, y: 0 }];
  assert.equal(curveYAt(ramp, 10), 100);
  assert.equal(curveYAt(ramp, 60), 50);
  assert.equal(curveYAt(ramp, 500), 0);
  assert.equal(curveYAt([{ x: 0, y: 5 }, { x: 10, y: 5 }, { x: 10, y: 20 }, { x: 20, y: 20 }], 10), 5, 'an upright edge: its first point');
  assert.equal(curveYAt([], 3), 0);
  const from = sampleCurveYs(ramp, 10, 100, 5);
  assert.deepEqual(from, [100, 75, 50, 25, 0]);
  const flat = [50, 50, 50, 50, 50];
  assert.deepEqual(mixCurveYs(from, flat, 0, 10, 100).map((p) => p.y), from);
  assert.deepEqual(mixCurveYs(from, flat, 1, 10, 100).map((p) => p.y), flat);
  assert.deepEqual(mixCurveYs(from, flat, 0.5, 10, 100), [{ x: 10, y: 75 }, { x: 35, y: 62.5 }, { x: 60, y: 50 }, { x: 85, y: 37.5 }, { x: 110, y: 25 }]);
  assert.deepEqual(mixCurveYs(null, flat, 0.2, 0, 4).map((p) => p.y), flat, 'nothing to come from: where it is going');
  assert.equal(morphProgress(0, 300), 0);
  assert.equal(morphProgress(300, 300), 1);
  assert.equal(morphProgress(10, 0), 1, 'no morph: there at once');

  assert.equal(ghostOpacity(0), 0.5);
  assert.equal(ghostOpacity(GHOST_HOLD_MS - 1), 0.5);
  assert.ok(ghostOpacity(GHOST_HOLD_MS + GHOST_FADE_MS / 2) < 0.3);
  assert.equal(ghostOpacity(GHOST_HOLD_MS + GHOST_FADE_MS), 0);
  assert.equal(glowAt(0), 1);
  assert.equal(glowAt(GLOW_MS), 0);
  assert.equal(glowAt(-5), 1, 'stamped a moment after the frame it is drawn in: no time ago');
  assert.equal(ghostOpacity(-5), 0.5);

  const lp = { filterType: 'lowpass', slope: 24 };
  assert.notEqual(curveShapeKey('filter', { filter: lp }), curveShapeKey('filter', { filter: { ...lp, filterType: 'notch' } }));
  assert.notEqual(curveShapeKey('filter', { filter: lp }), curveShapeKey('filter', { filter: { ...lp, slope: 12 } }));
  assert.equal(curveShapeKey('filter', { filter: { ...lp, cutoff: 0.1 } }), curveShapeKey('filter', { filter: { ...lp, cutoff: 0.9 } }), 'a cutoff moving is no change of shape');
  assert.notEqual(curveShapeKey('eq', { bands: [{ kind: 'peak' }] }), curveShapeKey('eq', { bands: [{ kind: 'lowshelf' }] }));
  assert.equal(curveShapeKey('eq', { bands: [{ kind: 'peak', gain: 0.1 }] }), curveShapeKey('eq', { bands: [{ kind: 'peak', gain: 0.9 }] }));
  assert.notEqual(curveShapeKey('wave', { wave: { shape: 'saw' } }), curveShapeKey('wave', { wave: { shape: 'sine' } }));
});

test('the dot: grown under the hand, a ring from a touch, a gain thrown, a tick at flat', () => {
  assert.equal(growScale(false, false), 1);
  assert.ok(growScale(true, false) > 1);
  assert.ok(growScale(true, true) > growScale(true, false), 'more while it is held');
  const first = rippleAt(0, 6), later = rippleAt(RIPPLE_MS / 2, 6);
  assert.equal(first.r, 6);
  assert.ok(later.r > first.r && later.alpha < first.alpha);
  assert.equal(rippleAt(RIPPLE_MS, 6), null);
  assert.equal(thrownAt(0).dy, 0);
  assert.ok(thrownAt(THROW_MS / 2).dy < -10, 'up');
  assert.equal(thrownAt(THROW_MS / 2).alpha, 1);
  assert.ok(thrownAt(THROW_MS * 0.9).alpha < 0.5);
  assert.equal(thrownAt(THROW_MS), null);
  assert.equal(tickAt(0), 1);
  assert.equal(tickAt(TICK_MS), 0);
  assert.equal(crossedFlat(0.4, 0.6), true);
  assert.equal(crossedFlat(0.7, 0.5), true, 'landing on flat is crossing to it');
  assert.equal(crossedFlat(0.6, 0.7), false);
  assert.equal(crossedFlat(0.5, 0.5), false);
  assert.equal(crossedFlat(undefined, 0.6), false, 'the first sight of a band is no crossing');
});

test('a filter\'s stop band is what it cuts; a wave scrolls a cycle, a dot crosses the plot, the shading breathes', () => {
  assert.deepEqual(stopBands('lowpass', 60, 10, 100, 20), [{ x: 60, w: 50 }]);
  assert.deepEqual(stopBands('highpass', 60, 10, 100, 20), [{ x: 10, w: 50 }]);
  assert.deepEqual(stopBands('bandpass', 60, 10, 100, 20), [{ x: 10, w: 30 }, { x: 80, w: 30 }]);
  assert.deepEqual(stopBands('notch', 60, 10, 100, 20), [{ x: 50, w: 20 }]);
  assert.deepEqual(stopBands('highpass', 10, 10, 100, 20), [], 'a high-pass at the bottom cuts nothing');
  assert.deepEqual(stopBands('bandpass', 15, 10, 100, 20), [{ x: 35, w: 75 }], 'kept on the plot');
  assert.equal(scrollPhase(0), 0);
  assert.equal(scrollPhase(SCROLL_MS / 2), 0.5);
  assert.equal(scrollPhase(SCROLL_MS), 0);
  assert.equal(scanPhase(SCAN_MS * 1.25), 0.25);
  assert.equal(breathAt(0), 1);
  assert.equal(breathAt(BREATH_MS), 0);
});

test('the catalogue: seven groups in order, 22 presets under Curve Display, each surviving its own file, last in the library', () => {
  assert.deepEqual(CURVE_PRESET_GROUPS.map((g) => g.id), ['attention', 'curve', 'dot', 'filter', 'eq', 'wave', 'demo']);
  assert.equal(CURVE_PRESETS.length, 22);
  for (const entry of CURVE_PRESETS) {
    assert.equal(entry.id, `ce:curve-display:${entry.slug}`);
    assert.equal(entry.preset.category, 'Curve Display');
    assert.equal(entry.type, 'CurveDisplay');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
    assert.ok(entry.what.length <= 60, `${entry.slug}: ${entry.what.length} characters, for a caption on a narrow tile`);
  }
  assert.deepEqual(COMPONENT_PRESETS.map((e) => e.component), COMPONENT_ORDER);
  assert.equal(COMPONENT_ORDER.at(-1), 'Curve Display');
  assert.equal(COMPONENT_PRESETS.at(-1).groups.reduce((n, g) => n + g.entries.length, 0), 22);
  assert.equal(presetComponentOf(display()), 'Curve Display');
});

test('all but Attention are one setting of the Curve section, each showing something more', () => {
  for (const entry of CURVE_PRESETS.filter((e) => e.group !== 'attention')) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    assert.equal(Object.keys(entry.preset.fields).length, 1, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^Curve\./, entry.slug);
    const fields = Object.fromEntries(Object.entries(entry.preset.fields).map(([k, v]) => [k.slice('Curve.'.length), v]));
    assert.ok(curveMoves(curveMotionOf(fields)), entry.slug);
    assert.ok(!['mode', 'filterType', 'cutoff', 'resonance', 'bands', 'waveShape', 'editable'].some((key) => key in fields), `${entry.slug} changes how it draws, not what it is`);
  }
  for (const entry of CURVE_PRESETS.filter((e) => e.group === 'attention')) assert.ok(Object.keys(entry.preset.animations).length, entry.slug);
  assert.deepEqual(byId('morph').preset.fields, { 'Curve.morphMs': 320 });
  assert.deepEqual(byId('band-tour').preset.fields, { 'Curve.demo': 'tour' });
});

test('a preset file keeps only the words, the range and the switches the display knows', () => {
  const read = (fields) => cleanPreset({ format: 'ceditor-animation-preset', version: 1, id: 'x', name: 'X', animations: {}, fields });
  assert.equal(read({ 'Curve.demo': 'wobble' }), null, 'nothing left: not a preset');
  assert.deepEqual(read({ 'Curve.demo': 'cycle', 'Curve.ghost': 1 }).fields, { 'Curve.demo': 'cycle' });
  assert.deepEqual(read({ 'Curve.morphMs': 99999 }).fields, { 'Curve.morphMs': 2000 });
  assert.equal(read({ 'Curve.cutoff': 0.2 }), null, 'where the filter sits is not a preset\'s to set');
  assert.equal(read({ 'Curve.mode': 'eq' }), null, 'nor what it draws');
  assert.equal(read({ 'Curve.cutoffSourceId': 'abc' }), null, 'nor what it follows');
});

test('refused with the reason: a mode\'s own preset on another mode, and what plays under the hand with no hand or no dot', () => {
  const refuses = (slug, fields) => curveRefuses(byId(slug).preset, display(fields));
  for (const slug of ['peak-glow', 'cutoff-line', 'stop-band', 'sweep']) {
    assert.equal(refuses(slug), '', `${slug}: a display draws a filter by default`);
    assert.match(refuses(slug, { mode: 'eq' }), /plays on a filter, and this display draws an equaliser: set Draws to One filter/);
  }
  for (const slug of ['band-lit', 'gain-thrown', 'flat-tick', 'band-tour']) {
    assert.match(refuses(slug), /plays on an equaliser, and this display draws a filter: set Draws to Equaliser/);
    assert.equal(refuses(slug, { mode: 'eq' }), '');
  }
  for (const slug of ['scroll', 'scan-dot', 'level-breath', 'shape-cycle']) {
    assert.match(refuses(slug, { mode: 'eq' }), /plays on a waveform, and this display draws an equaliser: set Draws to Waveform/);
    assert.equal(refuses(slug, { mode: 'wave' }), '');
  }
  for (const slug of ['grow-under-hand', 'ripple', 'guides', 'drag-readout']) {
    assert.equal(refuses(slug), '');
    assert.equal(refuses(slug, { mode: 'wave' }), '', `${slug} plays on any curve`);
    assert.match(refuses(slug, { editable: false }), /no hand/);
    assert.match(refuses(slug, { showDot: false }), /shows none/);
  }
  assert.match(refuses('gain-thrown', { mode: 'eq', editable: false }), /no hand/);
  for (const slug of ['draw-on', 'morph', 'ghost', 'line-glow', 'peak-glow', 'look-here', 'sweep']) {
    assert.equal(refuses(slug, { editable: false, showDot: false }), '', `${slug}: a script or a linked control moves it too`);
  }
  assert.equal(applyPresetPatch(createControl('Knob'), byId('ghost').preset).patch, null, 'nor on a knob');
});

test('the showcase: seven panels in seven sets, each tile a display wearing its preset, set to draw what shows it', () => {
  assert.deepEqual(CURVE_PANELS.map(([id]) => id), CURVE_PRESET_GROUPS.map((g) => `curve-display-${g.id}`));
  const sets = CURVE_PANELS.map(([, make]) => make().controlSet.id);
  assert.equal(new Set(sets).size, 7, `each its own set among the curve displays: ${sets.join(', ')}`);
  let worn = 0;
  for (const [id, make] of CURVE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const group = id.slice('curve-display-'.length);
    for (const entry of CURVE_PRESETS.filter((e) => e.group === group)) {
      const control = panel.controls.find((c) => c._children.Core.name === pascal(entry.slug));
      assert.ok(control, `${id}: ${pascal(entry.slug)}`);
      const curve = control._children.Curve;
      for (const [path, value] of Object.entries(entry.preset.fields)) assert.deepEqual(curve[path.slice('Curve.'.length)], value, `${entry.slug}: ${path}`);
      for (const animation of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(control._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${animation} linked`);
      }
      assert.equal(curveRefuses(entry.preset, resolveControlForSet(control, set)), '', `${entry.slug} fits`);
      for (const key of ['cutoffSourceId', 'resonanceSourceId', 'typeSourceId', 'waveSourceId', 'waveWidthSourceId', 'waveLevelSourceId']) {
        assert.equal(curve[key], '', `${entry.slug} follows nothing: ${key}`);
      }
      // What plays as the curve moves is moved by a Demo; what waits for a hand, a script or the panel's opening is not.
      const demo = curveDemoFor(curveMotionOf(curve), curve);
      if (['filter', 'eq', 'demo'].includes(group) || entry.slug === 'line-glow') assert.notEqual(demo, 'off', `${entry.slug} moves by itself`);
      else assert.equal(demo, 'off', `${entry.slug} waits`);
      worn += 1;
    }
  }
  assert.equal(worn, 22);
  for (const [id, make] of CURVE_PANELS) {
    const p = make();
    const controls = new Set(p.controls.map((c) => c._children.Core.name));
    for (const script of p.scripts ?? []) {
      for (const [, name] of script.source.matchAll(/'([A-Z][A-Za-z]+)'/g)) assert.ok(controls.has(name), `${id} ${script.name}: ${name}`);
    }
  }
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a curve display panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of CURVE_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 22 * 3, `${captions} captions`);
});
