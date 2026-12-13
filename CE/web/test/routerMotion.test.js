// The Router's motion as numbers (utils/routerMotion.js; docs/design/component-presets.md, The Router):
// what its settings read as, a Demo's input, the history and the trace kept, the nodes the input
// crosses, a lane's peak held and falling, and when a hand takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  ROUTER_DEMOS, routerMotionOf, routerMoves, sweepAt, breathAt, demoPlays, pushHistory, midiValue, flashAt, pushTrace,
  nodesCrossed, nextPeak, peakShown, wireLightAt, DEMO_RESUME_MS, SWEEP_MS, BREATH_MS, BREATH_IN_MS, BREATH_HOLD_MS,
  BREATH_OUT_MS, HISTORY_MS, TRACE_MS, PEAK_HOLD_MS, PEAK_FALL, FLASH_MS,
} from '../src/CE_Application/utils/routerMotion.js';

test('its settings: each switch true or false, a Demo a known word; none of it moves a router that has none', () => {
  assert.deepEqual(ROUTER_DEMOS, ['off', 'sweep', 'breath']);
  assert.equal(routerMoves(routerMotionOf({})), false);
  assert.equal(routerMotionOf({ demo: 'wobble' }).demo, 'off');
  assert.equal(routerMotionOf({ peakHold: 1 }).peakHold, false);
  for (const key of ['inputHistory', 'sourceLamp', 'inputValue', 'curveTrace', 'curveGlow', 'nodeFlash', 'laneWires', 'peakHold', 'laneGlow']) {
    assert.ok(routerMoves(routerMotionOf({ [key]: true })), key);
  }
});

test('Sweep: from where the input sits, all the way up and down, round in its own time', () => {
  for (const from of [0, 0.3, 0.75, 1]) assert.ok(Math.abs(sweepAt(0, from) - from) < 1e-9, String(from));
  const run = Array.from({ length: 100 }, (_, k) => sweepAt((k * SWEEP_MS) / 100, 0));
  assert.ok(Math.min(...run) < 0.01 && Math.max(...run) > 0.99);
  assert.ok(Math.abs(sweepAt(SWEEP_MS * 1.3, 0.2) - sweepAt(SWEEP_MS * 0.3, 0.2)) < 1e-9);
});

test('Breath: drawn in to a depth of its own, held, let go, a rest; each breath its own depth', () => {
  assert.equal(breathAt(0), 0);
  const depth = breathAt(BREATH_IN_MS + 10);
  assert.ok(depth >= 0.55 && depth <= 1);
  assert.equal(breathAt(BREATH_IN_MS + BREATH_HOLD_MS - 1), depth, 'held');
  assert.ok(breathAt(BREATH_IN_MS + BREATH_HOLD_MS + BREATH_OUT_MS / 2) < depth, 'let go');
  assert.equal(breathAt(BREATH_MS - 10), 0, 'a rest');
  const depths = new Set(Array.from({ length: 6 }, (_, k) => breathAt(k * BREATH_MS + BREATH_IN_MS + 10).toFixed(3)));
  assert.ok(depths.size >= 4, 'not every breath alike');
});

test('a hand on a node or a controller driving it takes the Demo over, and two seconds after it lets go the Demo moves again', () => {
  assert.equal(demoPlays(100, -1), true);
  assert.equal(demoPlays(100, -1, true), false);
  assert.equal(demoPlays(400 + DEMO_RESUME_MS - 1, 400), false);
  assert.equal(demoPlays(400 + DEMO_RESUME_MS, 400), true);
});

test('Input: two seconds of history kept; its value as a controller sends it; a flash over and gone', () => {
  let h = [];
  for (let t = 0; t < 4000; t += 40) h = pushHistory(h, t, (t % 1000) / 1000);
  assert.ok(h.every((p) => 3960 - p.t <= HISTORY_MS) && h.length > 20);
  assert.deepEqual([midiValue(0), midiValue(0.5), midiValue(1), midiValue(2)], [0, 64, 127, 127]);
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(FLASH_MS), 0);
});

test('Curve: the output\'s path kept a while; the nodes passed between two inputs, either way', () => {
  let tr = [];
  for (let t = 0; t < 3000; t += 50) tr = pushTrace(tr, t, t / 3000, (t / 3000) ** 2);
  assert.ok(tr.every((p) => 2950 - p.t <= TRACE_MS));
  const pts = [{ x: 0 }, { x: 0.3 }, { x: 0.6 }, { x: 1 }];
  assert.deepEqual(nodesCrossed(pts, 0.2, 0.7), [1, 2]);
  assert.deepEqual(nodesCrossed(pts, 0.7, 0.2), [1, 2], 'going down too');
  assert.deepEqual(nodesCrossed(pts, 0.4, 0.4), []);
});

test('Lanes: a peak held a moment, then falling, and taken again by a higher value', () => {
  let p = nextPeak(null, 0.8, 0);
  p = nextPeak(p, 0.3, 500);
  assert.equal(peakShown(p, 500), 0.8, 'held');
  assert.ok(Math.abs(peakShown(p, PEAK_HOLD_MS + 500) - (0.8 - 500 * PEAK_FALL)) < 1e-9, 'falling');
  p = nextPeak(p, 0.9, 1500);
  assert.equal(peakShown(p, 1500), 0.9, 'a higher value takes it');
  assert.notEqual(wireLightAt(0, 0), wireLightAt(0, 1));
});
