// orbitMotion.test.js — the Orbit's motion as numbers (utils/orbitMotion.js): the Demo's orbits (a
// satellite carried to a new orbit at a time by a hand drawn as one, the whole speeding up and slowing)
// and how a hand takes them over; laps, the hub, the arcs, the ticks; peaks, outputs, the scope; links and
// line-ups. What it draws is held in a browser by browser-checks/orbitShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  ORBIT_DEMOS, ORBIT_MOTION_SWITCHES, DEMO_RESUME_MS, DRAG_MOVE_MS, DRAG_SLOT_MS, SPEED_LAP_MS, LAP_MS, SPARK_MS, SCOPE_MS,
  ARC_DEG, EDGE_TICKS, LINEUP_DEG,
  orbitMotionOf, orbitMoves, dragDemoAt, speedPhaseAt, speedFactorAt, demoPlays, lapped, flashAt, hubPulseAt, angleOf, arcOf,
  ticksUnder, isPeak, sparkAt, outputOf, pushScope, linkOf, lineUps,
} from '../src/CE_Application/utils/orbitMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { orbitNodes } from '../src/CE_Application/utils/orbitLayout.js';

const NODES = orbitNodes(createControl('Orbit'));

test('every setting is off by default, and an orbit with none of it on draws as it always has', () => {
  assert.equal(orbitMoves(orbitMotionOf({})), false);
  assert.equal(orbitMotionOf({ demo: 'spin' }).demo, 'off');
  assert.equal(orbitMoves(orbitMotionOf({ demo: 'drag' })), true);
  assert.equal(orbitMoves(orbitMotionOf({ links: 1 })), false, 'a switch is true or it is off');
  const fresh = createControl('Orbit')._children.Orbit;
  assert.equal(orbitMoves(orbitMotionOf(fresh)), false);
  for (const key of [...ORBIT_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(ORBIT_DEMOS, ['off', 'drag', 'speed']);
});

test('the Drag demo\'s hand carries one satellite at a time to a new orbit, the shorter way round, and leaves it', () => {
  const start = dragDemoAt(0, NODES);
  assert.equal(start.holding, 0);
  assert.deepEqual(start.nodes.map((n) => [n.radius, n.angle]), NODES.map((n) => [n.radius, n.angle]), 'from where they were');
  const there = dragDemoAt(DRAG_MOVE_MS + 10, NODES);
  assert.equal(there.holding, -1, 'let go');
  assert.ok(there.sinceLetGo === 10);
  assert.notDeepEqual([there.nodes[0].radius, there.nodes[0].angle], [NODES[0].radius, NODES[0].angle], 'moved');
  assert.deepEqual(there.nodes.slice(1).map((n) => [n.radius, n.angle]), NODES.slice(1).map((n) => [n.radius, n.angle]), 'the others not');
  const next = dragDemoAt(DRAG_SLOT_MS + DRAG_MOVE_MS + 10, NODES);
  assert.deepEqual([next.nodes[0].radius, next.nodes[0].angle], [there.nodes[0].radius, there.nodes[0].angle], 'the first stays where it was left');
  assert.equal(dragDemoAt(DRAG_SLOT_MS + 1, NODES).holding, 1, 'the next satellite');
  let last = dragDemoAt(0, NODES).nodes[0];
  for (let t = 20; t <= DRAG_MOVE_MS; t += 20) {
    const n0 = dragDemoAt(t, NODES).nodes[0];
    assert.ok(Math.abs(n0.angle - last.angle) <= 180 / 20 + 1e-6 && Math.abs(n0.radius - last.radius) < 0.1, `smooth at ${t}`);
    last = n0;
  }
  assert.deepEqual(dragDemoAt(500, []).nodes, []);
});

test('the Speed demo turns the orbit faster and slower, smoothly, never backwards', () => {
  assert.ok(Math.abs(speedFactorAt(0) - 0.2) < 1e-9 && Math.abs(speedFactorAt(SPEED_LAP_MS / 2) - 1.8) < 1e-9);
  let travelled = 0;
  let prev = speedPhaseAt(0, 0.3);
  for (let t = 16; t < SPEED_LAP_MS; t += 16) {
    const p = speedPhaseAt(t, 0.3);
    const step = ((p - prev) % 1 + 1) % 1;
    assert.ok(step < 0.02, `step ${step} at ${t}`);
    travelled += step;
    prev = p;
  }
  assert.ok(Math.abs(travelled - 0.3 * SPEED_LAP_MS / 1000) < 0.01, `${travelled.toFixed(3)} cycles in a lap of the swell: as many as its rate gives`);
});

test('a hand dragging a satellite takes the Demo over, and it moves things again a while after', () => {
  assert.equal(demoPlays(5000, -1), true);
  assert.equal(demoPlays(5000, -1, true), false);
  assert.equal(demoPlays(5000, 4000), false);
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('paths: a lap as a satellite comes round, the hub at the cycle\'s start, the arc behind, the ticks under', () => {
  assert.equal(lapped(0.95, 0.02, 1), true);
  assert.equal(lapped(0.2, 0.3, 1), false);
  assert.equal(lapped(0.49, 0.51, 2), true, 'twice a cycle at a ratio of 2');
  assert.equal(lapped(0.51, 0.49, -2), true, 'going the other way');
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(LAP_MS), 0);
  assert.equal(hubPulseAt(0), 1);
  assert.equal(hubPulseAt(0.5), 0);
  const n = { angle: 90, ratio: 1, radius: 0.5 };
  assert.equal(angleOf(n, 0.25), 180);
  assert.deepEqual(arcOf(n, 0), { from: 90 - ARC_DEG, to: 90 });
  assert.deepEqual(arcOf({ ...n, ratio: -1 }, 0), { from: 90 + ARC_DEG, to: 90 }, 'behind it, the way it goes');
  assert.deepEqual(ticksUnder([{ angle: 0, ratio: 1, enabled: true }, { angle: 90, ratio: 1, enabled: false }], 0), [0]);
  assert.equal(EDGE_TICKS, 36);
});

test('output: a peak at the top of a swing, a spark, each output, the scope keeping a while', () => {
  assert.equal(isPeak(0.8, 0.95, 0.9), true);
  assert.equal(isPeak(0.2, 0.4, 0.3), false, 'not a low bump');
  assert.equal(isPeak(0.9, 0.9, 0.95), false);
  const k = sparkAt(10);
  assert.ok(sparkAt(SPARK_MS * 0.8).r > k.r && sparkAt(SPARK_MS) === null);
  assert.equal(outputOf({ ...NODES[0], enabled: false }, 0.3), 0);
  assert.ok(outputOf(NODES[0], 0.25) >= 0 && outputOf(NODES[0], 0.25) <= 1);
  let h = [];
  for (let t = 0; t <= 3000; t += 50) h = pushScope(h, t, [t / 3000]);
  assert.ok(h.every((p) => 3000 - p.t <= SCOPE_MS) && h.length > 20);
});

test('links: brighter the closer; a line-up where two angles meet', () => {
  assert.equal(linkOf({ x: 0, y: 0 }, { x: 0, y: 0 }), 1);
  assert.ok(linkOf({ x: -0.5, y: 0 }, { x: 0.5, y: 0 }) < linkOf({ x: 0, y: 0 }, { x: 0.2, y: 0 }));
  const two = [{ angle: 0, ratio: 1, enabled: true }, { angle: 3, ratio: 1, enabled: true }, { angle: 180, ratio: 1, enabled: true }];
  assert.deepEqual(lineUps(two, 0), ['0:1']);
  assert.deepEqual(lineUps([{ angle: 0, ratio: 1 }, { angle: LINEUP_DEG + 1, ratio: 1 }], 0), []);
  assert.deepEqual(lineUps([{ angle: 359, ratio: 1 }, { angle: 2, ratio: 1 }], 0), ['0:1'], 'across 0°');
});
