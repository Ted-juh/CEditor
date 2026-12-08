// The Curve Display's model (utils/curveLayout.js): the response it draws, where its dot sits,
// what a drag of the dot means, and what it reads from a selector's label.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  CURVE_FILTER_TYPES, CURVE_FLOOR_DB, curveCutoffFromHz, curveDbAt, curveDbRange, curveDotDb, curveDotPx,
  curveDrag, curveFilter, curveGeometry, curveGridDb, curveGridHz, curveHz, curveNormal, curvePoints,
  curveRange, curveTypeFromText, curveXForHz, curveYForDb, formatCurveHz,
} from '../src/CE_Application/utils/curveLayout.js';
import { COMPONENT_TYPES } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';

const cfg = SECTION_DEFAULTS.Curve;
const near = (a, b, tolerance, what) => assert.ok(Math.abs(a - b) <= tolerance, `${what}: ${a} is not within ${tolerance} of ${b}`);
const flat = (filterType, slope, cutoff = 0.5) => ({ filterType, slope, cutoff, resonance: 0 });

test('the type has a section of its own and exports nothing to a host', () => {
  assert.deepEqual(COMPONENT_TYPES.CurveDisplay.sections, ['Background', 'Curve', 'Text', 'Effects', 'Scripts']);
  assert.deepEqual(COMPONENT_TYPES.CurveDisplay.exportValues, []);
  assert.ok(CURVE_FILTER_TYPES.includes(cfg.filterType));
});

test('the cutoff is spread evenly in octaves between Lowest and Highest', () => {
  assert.equal(curveHz(0, cfg), 20);
  near(curveHz(1, cfg), 20000, 1e-6, 'top');
  near(curveHz(0.5, cfg), Math.sqrt(20 * 20000), 1e-6, 'middle');
  near(curveCutoffFromHz(curveHz(0.37, cfg), cfg), 0.37, 1e-9, 'round trip');
  // A range that is upside down or empty is kept usable rather than dividing by zero.
  assert.deepEqual(curveRange({ lowestHz: 500, highestHz: 100 }), { low: 500, high: 1000 });
  assert.deepEqual(curveRange({ lowestHz: -3, highestHz: 'x' }), { low: 1, high: 20000 });
});

test('a flat low-pass is 3 dB down at its cutoff, and a 24 dB one 6', () => {
  const fc = curveHz(0.5, cfg);
  near(curveDbAt(fc, flat('lowpass', 12), cfg), -3.01, 0.01, '12 dB at cutoff');
  near(curveDbAt(fc, flat('lowpass', 24), cfg), -6.02, 0.01, '24 dB at cutoff');
  near(curveDbAt(fc, flat('highpass', 12), cfg), -3.01, 0.01, 'high-pass at cutoff');
  near(curveDbAt(fc / 100, flat('lowpass', 24), cfg), 0, 0.01, 'pass band');
});

test('the slopes are the slopes they are named for', () => {
  const fc = curveHz(0.3, cfg);
  const perOctave = (filter, from) => curveDbAt(fc * from * 2, filter, cfg) - curveDbAt(fc * from, filter, cfg);
  near(perOctave(flat('lowpass', 12, 0.3), 8), -12, 0.2, 'low-pass 12');
  near(perOctave(flat('lowpass', 24, 0.3), 8), -24, 0.2, 'low-pass 24');
  near(perOctave(flat('highpass', 12, 0.3), 1 / 16), 12, 0.2, 'high-pass 12');
  near(perOctave(flat('highpass', 24, 0.3), 1 / 16), 24, 0.2, 'high-pass 24');
  // A band-pass falls away on both sides; a notch is flat away from the cutoff and gone at it.
  assert.ok(curveDbAt(fc / 8, flat('bandpass', 12, 0.3), cfg) < -12);
  assert.ok(curveDbAt(fc * 8, flat('bandpass', 12, 0.3), cfg) < -12);
  near(curveDbAt(fc, flat('bandpass', 12, 0.3), cfg), 0, 0.01, 'band-pass peak');
  near(curveDbAt(fc / 50, flat('notch', 12, 0.3), cfg), 0, 0.05, 'notch, away');
  assert.ok(curveDbAt(fc, flat('notch', 12, 0.3), cfg) < CURVE_FLOOR_DB);
});

test('full resonance stands the peak as tall as the Peak setting, and the dot is on the curve', () => {
  for (const filterType of ['lowpass', 'highpass', 'bandpass']) {
    for (const slope of [12, 24]) {
      for (const resonance of [0, 0.4, 1]) {
        const filter = { filterType, slope, cutoff: 0.5, resonance };
        near(curveDotDb(filter, cfg), curveDbAt(curveHz(0.5, cfg), filter, cfg), 0.01, `${filterType} ${slope} at ${resonance}`);
      }
      const rise = curveDotDb({ filterType, slope, cutoff: 0.5, resonance: 1 }, cfg) - curveDotDb(flat(filterType, slope), cfg);
      near(rise, cfg.resonanceDb, 1e-9, `${filterType} ${slope} rise`);
    }
  }
  // A notch has no height at its cutoff; its dot rides above, by resonance.
  assert.equal(curveDotDb({ filterType: 'notch', slope: 12, cutoff: 0.5, resonance: 0.5 }, cfg), cfg.resonanceDb / 2);
});

test('the plot maps hertz and dB onto its rectangle, and never draws outside it', () => {
  const geom = curveGeometry(240, 140, 10);
  assert.deepEqual(geom, { x0: 10, y0: 10, w: 220, h: 120 });
  assert.equal(curveXForHz(20, geom, cfg), 10);
  near(curveXForHz(20000, geom, cfg), 230, 1e-9, 'right edge');
  const { top, bottom } = curveDbRange(cfg);
  assert.equal(curveYForDb(top, geom, cfg), 10);
  assert.equal(curveYForDb(bottom, geom, cfg), 130);
  assert.equal(curveYForDb(-500, geom, cfg), 130);
  const filter = { filterType: 'lowpass', slope: 24, cutoff: 0.6, resonance: 1 };
  const points = curvePoints(filter, geom, cfg);
  assert.ok(points.length > 100);
  for (const p of points) assert.ok(p.x >= 10 && p.x <= 230 && p.y >= 10 && p.y <= 130, `${p.x},${p.y}`);
  for (let i = 1; i < points.length; i += 1) assert.ok(points[i].x >= points[i - 1].x);
  // One of them is the cutoff itself, so a narrow peak is drawn at its true height.
  const dot = curveDotPx(filter, geom, cfg);
  assert.ok(points.some((p) => Math.abs(p.x - dot.px) < 1e-9 && Math.abs(p.y - dot.py) < 0.01));
});

test('dragging the dot keeps it under the pointer, and Shift is a tenth of that', () => {
  const geom = curveGeometry(240, 140, 10);
  const start = { cutoff: 0.5, resonance: 0.5 };
  const filter = (pos) => ({ filterType: 'lowpass', slope: 24, ...pos });
  const before = curveDotPx(filter(start), geom, cfg);
  const moved = curveDrag(start, 44, -10, geom, cfg);
  const after = curveDotPx(filter(moved), geom, cfg);
  near(after.px - before.px, 44, 1e-9, 'sideways');
  near(after.py - before.py, -10, 1e-9, 'up');
  const fine = curveDrag(start, 44, -10, geom, cfg, true);
  near(fine.cutoff - start.cutoff, (moved.cutoff - start.cutoff) / 10, 1e-12, 'fine cutoff');
  near(fine.resonance - start.resonance, (moved.resonance - start.resonance) / 10, 1e-12, 'fine resonance');
  assert.deepEqual(curveDrag(start, 9999, 9999, geom, cfg), { cutoff: 1, resonance: 0 });
  assert.deepEqual(curveDrag(start, -9999, -9999, geom, cfg), { cutoff: 0, resonance: 1 });
  // No peak to draw: up and down has nothing to change.
  assert.equal(curveDrag(start, 0, -50, geom, { ...cfg, resonanceDb: 0 }).resonance, 0.5);
});

test('the grid is the decades inside the range and every 12 dB', () => {
  assert.deepEqual(curveGridHz(cfg).map((g) => g.label), ['100', '1k', '10k']);
  assert.deepEqual(curveGridHz({ lowestHz: 100, highestHz: 1000 }), []);
  assert.deepEqual(curveGridDb(cfg), [24, 12, 0, -12, -24, -36]);
});

test('the readout says hertz, then kilohertz', () => {
  assert.equal(formatCurveHz(87.6), '88 Hz');
  assert.equal(formatCurveHz(1234), '1.23 kHz');
  assert.equal(formatCurveHz(12345), '12.3 kHz');
});

test('a selector label names a type, a slope, both or neither', () => {
  const read = (text) => curveTypeFromText(text);
  assert.deepEqual(read('LP 24'), { filterType: 'lowpass', slope: 24 });
  assert.deepEqual(read('LPF'), { filterType: 'lowpass', slope: null });
  assert.deepEqual(read('High Pass'), { filterType: 'highpass', slope: null });
  assert.deepEqual(read('HP12'), { filterType: 'highpass', slope: 12 });
  assert.deepEqual(read('BPF 12 dB'), { filterType: 'bandpass', slope: 12 });
  assert.deepEqual(read('Band-pass 4-pole'), { filterType: 'bandpass', slope: 24 });
  assert.deepEqual(read('Notch'), { filterType: 'notch', slope: null });
  assert.deepEqual(read('Band stop'), { filterType: 'notch', slope: null });
  assert.deepEqual(read('2 Pole'), { filterType: null, slope: 12 });
  assert.deepEqual(read('Bypass'), { filterType: null, slope: null });
  assert.deepEqual(read(''), { filterType: null, slope: null });
});

test('what the links say is laid over the display\'s own settings, and only where they say it', () => {
  const own = { ...cfg, filterType: 'highpass', slope: 12, cutoff: 0.2, resonance: 0.1 };
  assert.deepEqual(curveFilter(own), { filterType: 'highpass', slope: 12, cutoff: 0.2, resonance: 0.1 });
  assert.deepEqual(curveFilter(own, { cutoff: 0.9 }), { filterType: 'highpass', slope: 12, cutoff: 0.9, resonance: 0.1 });
  assert.deepEqual(curveFilter(own, { resonance: 2, typeText: 'LP' }), { filterType: 'lowpass', slope: 12, cutoff: 0.2, resonance: 1 });
  assert.deepEqual(curveFilter(own, { typeText: 'Off' }), { filterType: 'highpass', slope: 12, cutoff: 0.2, resonance: 0.1 });
  assert.equal(curveNormal({ value: 64, min: 0, max: 127 }), 64 / 127);
  assert.equal(curveNormal({ value: 5, min: 5, max: 5 }), 0);
  assert.equal(curveNormal(null), null);
});

test('its Type link takes a selector, and its other two a knob or slider', async () => {
  const { createControl } = await import('../src/CE_Application/models/componentTypes.js');
  const { sourceAccepts, controlSources } = await import('../src/CE_Application/utils/controlSources.js');
  const named = (type, name) => createControl(type, { name });
  const knob = named('Knob', 'Cutoff'), combo = named('Combobox', 'Kind'), radio = named('RadioButtonGroup', 'Mode');
  const list = named('Listbox', 'Types'), toggle = named('ToggleButton', 'On'), curve = named('CurveDisplay', 'Filter');
  const all = [knob, combo, radio, list, toggle, curve];
  assert.deepEqual(controlSources(all, 'choice', curve._children.Core.id).map((s) => s.name), ['Kind', 'Mode', 'Types']);
  assert.deepEqual(controlSources(all, 'range', curve._children.Core.id).map((s) => s.name), ['Cutoff']);
  assert.equal(sourceAccepts('choice', knob), false);
  assert.equal(sourceAccepts('choice', toggle), false);
  // A new display draws its own defaults, and holds no link.
  assert.equal(curve._children.Curve.cutoffSourceId, '');
  assert.equal(curve._children.Curve.slope, '24');
});

/* ------------------------------------------------------------------------ equaliser mode */

const eqCfg = { ...cfg, mode: 'eq' };
const one = (kind, gain, q = 0.35, freq = 0.5) => [{ id: 'b', kind, freq, gain, q }];

test('an equaliser\'s plot is even about 0 dB, and a filter\'s falls away below it', async () => {
  const m = await import('../src/CE_Application/utils/curveLayout.js');
  assert.equal(m.curveMode(cfg), 'filter');
  assert.equal(m.curveMode({ mode: 'EQ' }), 'eq');
  assert.equal(m.curveMode({ mode: 'spectrum' }), 'filter');
  assert.deepEqual(m.curveDbRange(eqCfg), { top: 24, bottom: -24 });
  assert.deepEqual(m.curveDbRange({ ...eqCfg, gainDb: 12 }), { top: 18, bottom: -18 });
  assert.equal(curveDbRange(cfg).bottom, CURVE_FLOOR_DB);
  assert.deepEqual(m.curveGridDb(eqCfg), [24, 12, 0, -12]);
});

test('a bell reaches its gain at its frequency and nothing far from it; narrower is narrower', async () => {
  const m = await import('../src/CE_Application/utils/curveLayout.js');
  const fc = curveHz(0.5, eqCfg);
  near(m.curveEqDbAt(fc, one('peak', 1), eqCfg), 18, 1e-9, 'full boost');
  near(m.curveEqDbAt(fc, one('peak', 0), eqCfg), -18, 1e-9, 'full cut');
  near(m.curveEqDbAt(fc, one('peak', 0.75), eqCfg), 9, 1e-9, 'half boost');
  assert.equal(m.curveEqDbAt(fc, one('peak', 0.5), eqCfg), 0);
  near(m.curveEqDbAt(fc / 100, one('peak', 1), eqCfg), 0, 0.05, 'far below');
  near(m.curveEqDbAt(fc * 100, one('peak', 1), eqCfg), 0, 0.05, 'far above');
  const octaveUp = (q) => m.curveEqDbAt(fc * 2, one('peak', 1, q), eqCfg);
  assert.ok(octaveUp(0) > octaveUp(0.5) && octaveUp(0.5) > octaveUp(1), 'width narrows the bell');
  near(m.curveBandQ({ q: 0 }), 0.4, 1e-12, 'broadest');
  near(m.curveBandQ({ q: 1 }), 10, 1e-9, 'narrowest');
  // A boost and the same cut are mirror images.
  near(m.curveEqDbAt(fc * 1.5, one('peak', 0.8), eqCfg), -m.curveEqDbAt(fc * 1.5, one('peak', 0.2), eqCfg), 1e-9, 'mirror');
});

test('a shelf holds its gain on its own side, half of it at its frequency, and none on the other', async () => {
  const m = await import('../src/CE_Application/utils/curveLayout.js');
  const fc = curveHz(0.5, eqCfg);
  near(m.curveEqDbAt(fc / 200, one('lowshelf', 1), eqCfg), 18, 0.01, 'low shelf, below');
  near(m.curveEqDbAt(fc, one('lowshelf', 1), eqCfg), 9, 1e-9, 'low shelf, at');
  near(m.curveEqDbAt(fc * 200, one('lowshelf', 1), eqCfg), 0, 0.01, 'low shelf, above');
  near(m.curveEqDbAt(fc * 200, one('highshelf', 0), eqCfg), -18, 0.01, 'high shelf cut, above');
  near(m.curveEqDbAt(fc, one('highshelf', 0), eqCfg), -9, 1e-9, 'high shelf cut, at');
  near(m.curveEqDbAt(fc / 200, one('highshelf', 0), eqCfg), 0, 0.01, 'high shelf cut, below');
});

test('the bands add, and the links are laid over each band\'s own values', async () => {
  const m = await import('../src/CE_Application/utils/curveLayout.js');
  const own = { ...eqCfg, bands: [
    { id: 'b0', kind: 'lowshelf', freq: 0.2, gain: 0.75, q: 0.35 },
    { id: 'b1', kind: 'nonsense', freq: 0.6, gain: 0.25, q: 0.9 },
  ] };
  const bands = m.curveBands(own);
  assert.deepEqual(bands.map((b) => b.kind), ['lowshelf', 'peak']);
  const hz = curveHz(0.4, own);
  near(m.curveEqDbAt(hz, bands, own), m.curveEqDbAt(hz, [bands[0]], own) + m.curveEqDbAt(hz, [bands[1]], own), 1e-9, 'sum');
  const live = m.curveBands(own, [{ gain: 1 }, { freq: 0.1, q: 2 }]);
  assert.deepEqual(live.map((b) => [b.freq, b.gain, b.q]), [[0.2, 1, 0.35], [0.1, 0.25, 1]]);
  assert.deepEqual(m.curveBands({}), []);
  // The default bands are flat: a new equaliser is a straight line at 0 dB.
  const flatBands = m.curveBands(eqCfg);
  assert.equal(flatBands.length, 4);
  for (const t of [0, 0.3, 0.5, 1]) assert.equal(m.curveEqDbAt(curveHz(t, eqCfg), flatBands, eqCfg), 0);
});

test('a band\'s dot is found under the pointer, and a drag keeps it there', async () => {
  const m = await import('../src/CE_Application/utils/curveLayout.js');
  const geom = curveGeometry(240, 140, 10);
  const bands = m.curveBands({ ...eqCfg, bands: [
    { id: 'a', kind: 'peak', freq: 0.25, gain: 0.5, q: 0.35 },
    { id: 'b', kind: 'peak', freq: 0.75, gain: 1, q: 0.35 },
  ] });
  assert.deepEqual(m.curveBandPx(bands[0], geom, eqCfg), { px: 65, py: 70 });
  near(m.curveBandPx(bands[1], geom, eqCfg).py, 25, 1e-9, 'full gain, a quarter of the way down a ±24 dB plot');
  assert.equal(m.curveBandAt(bands, geom, eqCfg, 67, 73), 0);
  assert.equal(m.curveBandAt(bands, geom, eqCfg, 170, 30), 1);
  assert.equal(m.curveBandAt(bands, geom, eqCfg, 120, 70), -1, 'between the two is neither');
  const moved = m.curveBandDrag(bands[0], 22, -15, geom, eqCfg);
  const after = m.curveBandPx({ ...bands[0], ...moved }, geom, eqCfg);
  near(after.px, 87, 1e-9, 'sideways');
  near(after.py, 55, 1e-9, 'up');
  const fine = m.curveBandDrag(bands[0], 22, -15, geom, eqCfg, true);
  near(fine.freq - 0.25, (moved.freq - 0.25) / 10, 1e-12, 'fine');
  assert.deepEqual(m.curveBandDrag(bands[0], 9999, 9999, geom, eqCfg), { freq: 1, gain: 0 });
  // The curve passes through a sample at each band, so a narrow bell is drawn at its full height.
  const sharp = m.curveBands({ ...eqCfg, bands: [{ id: 'a', kind: 'peak', freq: 0.4321, gain: 1, q: 1 }] });
  const dot = m.curveBandPx(sharp[0], geom, eqCfg);
  assert.ok(m.curveEqPoints(sharp, geom, eqCfg).some((p) => Math.abs(p.x - dot.px) < 1e-9 && Math.abs(p.y - dot.py) < 1e-6));
  assert.equal(m.formatCurveDb(6), '+6.0 dB');
  assert.equal(m.formatCurveDb(-12.46), '-12.5 dB');
  assert.equal(m.formatCurveDb(0), '0.0 dB');
});

test('a band is added flat and unlinked, and the last one stays', async () => {
  const { componentListWithElement, componentListWithoutElement } = await import('../src/CE_Application/utils/componentElements.js');
  const bands = SECTION_DEFAULTS.Curve.bands;
  const grown = componentListWithElement('Curve', 'bands', bands, SECTION_DEFAULTS.Curve);
  assert.equal(grown.length, 5);
  assert.deepEqual(grown[4], { id: 'b4', kind: 'peak', freq: 0.5, gain: 0.5, q: 0.35, freqSourceId: '', gainSourceId: '', qSourceId: '' });
  assert.equal(componentListWithoutElement('Curve', 'bands', bands, 1).length, 3);
  assert.equal(componentListWithoutElement('Curve', 'bands', [bands[0]], 0), null);
});
