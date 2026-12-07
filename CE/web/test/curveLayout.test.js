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
