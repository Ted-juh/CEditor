// macroMotion.test.js — the Macro's motion as numbers (utils/macroMotion.js): the Demo's knob (swept end
// to end, recalled by a hand drawn as one, wandering) and how a hand takes it over; what was drawn a
// moment ago, the trail and the ticks; each lane's reach, its curve, an end reached, the chevrons; a
// value thrown. What it draws is held in a browser by browser-checks/macroShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  MACRO_DEMOS, MACRO_MOTION_SWITCHES, DEMO_RESUME_MS, SWEEP_MS, RECALL_TURN_MS, RECALL_SLOT_MS, RECALL_PLACES, TRAIL_MS, ACTIVE_MS,
  FLASH_MS, THROW_MS, RING_TICKS,
  macroMotionOf, macroMoves, recallHandAt, demoValueAt, demoPlays, pushHistory, valueAt, trailSegments, ringTicks, glowOf,
  activityAt, flowAt, reachOf, curvePoints, reachedEnd, flashAt, chevronShift, thrownAt, valueText, wirePoint,
} from '../src/CE_Application/utils/macroMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { macroSlotValue } from '../src/CE_Application/utils/macroLayout.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

test('every setting is off by default, and a macro with none of it on draws as it always has', () => {
  assert.equal(macroMoves(macroMotionOf({})), false);
  assert.equal(macroMotionOf({ demo: 'spin' }).demo, 'off');
  assert.equal(macroMoves(macroMotionOf({ demo: 'recall' })), true);
  assert.equal(macroMoves(macroMotionOf({ wires: 'yes' })), false, 'a switch is true or it is off');
  const fresh = createControl('Macro')._children.Macro;
  assert.equal(macroMoves(macroMotionOf(fresh)), false);
  for (const key of [...MACRO_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(MACRO_DEMOS, ['off', 'sweep', 'recall', 'wander']);
});

test('the Sweep begins where the knob is and goes end to end, smoothly; Wander stays inside, smoothly', () => {
  assert.ok(near(demoValueAt('sweep', 0, 0.28), 0.28, 1e-6), 'from the knob');
  const sweep = Array.from({ length: 200 }, (_, i) => demoValueAt('sweep', (i * SWEEP_MS) / 200, 0.28));
  assert.ok(Math.min(...sweep) < 0.01 && Math.max(...sweep) > 0.99, 'end to end');
  for (const kind of ['sweep', 'wander']) {
    for (let t = 16; t < 12000; t += 16) {
      const step = Math.abs(demoValueAt(kind, t, 0.28) - demoValueAt(kind, t - 16, 0.28));
      assert.ok(step < 0.03, `${kind} at ${t}: ${step}`);
      const v = demoValueAt(kind, t, 0.28);
      assert.ok(v >= 0 && v <= 1);
    }
  }
  assert.equal(demoValueAt('off', 100, 0.3), null);
});

test('the Recall hand turns the knob to each place in turn, lets go, and holds it there', () => {
  const first = recallHandAt(0, 0.28);
  assert.deepEqual([first.holding, first.to], [true, RECALL_PLACES[0]]);
  assert.ok(near(first.value, 0.28), 'from where the knob was');
  const mid = recallHandAt(RECALL_TURN_MS / 2, 0.28);
  assert.ok(mid.holding && mid.value < 0.28 && mid.value > RECALL_PLACES[0]);
  const held = recallHandAt(RECALL_TURN_MS + 10, 0.28);
  assert.deepEqual([held.holding, held.value, held.sinceLetGo], [false, RECALL_PLACES[0], 10]);
  const next = recallHandAt(RECALL_SLOT_MS + RECALL_TURN_MS + 1, 0.28);
  assert.equal(next.to, RECALL_PLACES[1]);
  assert.equal(demoValueAt('recall', RECALL_SLOT_MS * 2 + RECALL_TURN_MS + 5, 0.28), RECALL_PLACES[2]);
});

test('a hand takes the Demo over, and it turns the knob again a while after the hand lets go', () => {
  assert.equal(demoPlays(5000, -1), true);
  assert.equal(demoPlays(5000, -1, true), false);
  assert.equal(demoPlays(5000, 4000), false);
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('what was drawn a moment ago: the history, a value at a time, the trail behind the pointer', () => {
  let h = [];
  for (let t = 0; t <= 600; t += 20) h = pushHistory(h, t, t / 1000);
  assert.ok(near(valueAt(h, 300), 0.3), 'at a sample');
  assert.ok(near(valueAt(h, 310), 0.31, 1e-9), 'between two');
  assert.equal(valueAt(h, -50), 0, 'its first before it began');
  assert.equal(valueAt(h, 9999), 0.6, 'its last after');
  assert.equal(valueAt([], 100, 0.4), 0.4);
  const kept = pushHistory(h, 2000, 1);
  assert.ok(kept.every((p) => 2000 - p.t <= 900), 'only the last while');
  const trail = trailSegments(h, 600);
  assert.ok(trail.length > 3 && trail.every((s, i) => i === 0 || s.alpha < trail[i - 1].alpha), 'newest brightest');
  assert.ok(near(trail[0].b, 0.6) && trail.at(-1).a >= 0.6 - TRAIL_MS / 1000 - 1e-9);
  assert.deepEqual(trailSegments([{ t: 0, v: 0.5 }], 600), [], 'nothing behind a knob at rest');
});

test('the ring: its ticks lit as the turn passes, its glow by how far round', () => {
  const ticks = ringTicks(0.5);
  assert.equal(ticks.length, RING_TICKS);
  assert.equal(ticks.filter((t) => t.lit).length, Math.floor((RING_TICKS - 1) / 2) + 1);
  assert.equal(ringTicks(0).filter((t) => t.lit).length, 1);
  assert.equal(ringTicks(1).filter((t) => t.lit).length, RING_TICKS);
  assert.ok(glowOf(1) > glowOf(0.5) && glowOf(0) > 0);
});

test('the lanes: busy as they move, light running the way they move, their reach, their curve, an end reached', () => {
  assert.equal(activityAt(0), 1);
  assert.equal(activityAt(ACTIVE_MS), 0);
  assert.ok(flowAt(350, 1) > flowAt(100, 1), 'up the bar');
  assert.ok(flowAt(350, -1) < flowAt(100, -1), 'down it');
  const slot = { depth: -0.5, curve: 'linear', min: 0.2, max: 0.8 };
  const reach = reachOf(slot);
  assert.ok(near(reach.lo, macroSlotValue(1, slot)) && near(reach.hi, macroSlotValue(0, slot)), 'from end to end of the knob');
  const pts = curvePoints({ depth: 1, curve: 'exp', min: 0, max: 1 }, 4);
  assert.deepEqual(pts.map((p) => p.y), [0, 0.0625, 0.25, 0.5625, 1], 'the curve it follows');
  const full = reachOf({ depth: 1, curve: 'linear', min: 0, max: 1 });
  assert.equal(reachedEnd(0.9, 1, full), true);
  assert.equal(reachedEnd(1, 1, full), false, 'only as it gets there');
  assert.equal(reachedEnd(0.4, 0.5, full), false);
  assert.equal(reachedEnd(0.4, 0.5, { lo: 0.5, hi: 0.5 }), false, 'a lane that cannot move has no end to reach');
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.ok(chevronShift(100) > chevronShift(400), 'running back');
});

test('a value thrown up and fading; the number as the readout says it; the wire\'s path', () => {
  const t = thrownAt(10);
  const late = thrownAt(THROW_MS * 0.8);
  assert.ok(t.a === 1 && late.dy < t.dy && late.a < 1);
  assert.equal(thrownAt(THROW_MS), null);
  assert.deepEqual([0.284, 1.2, -1, 0.5].map(valueText), ['28', '100', '0', '50']);
  const a = { x: 0, y: 0 };
  const b = { x: 20, y: 40 };
  assert.deepEqual(wirePoint(a, b, 0), a);
  assert.deepEqual(wirePoint(a, b, 1), b);
  assert.ok(near(wirePoint(a, b, 0.5).y, 20) && near(wirePoint(a, b, 0.5).x, 10), 'halfway between');
});
