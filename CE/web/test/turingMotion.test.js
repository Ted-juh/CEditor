// turingMotion.test.js — the Turing machine's motion as numbers (utils/turingMotion.js): the Demo's
// registers (a shape drawn across by a hand drawn as one, an evolution from locked to wild and back) and
// how a hand takes them over; the steps the head left, the seam, a flash, a value thrown, a ring, a ghost,
// a change, the lock. What it draws is held in a browser by browser-checks/turingShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  TURING_DEMOS, TURING_MOTION_SWITCHES, DEMO_RESUME_MS, SEED_DRAW_MS, SEED_SLOT_MS, DRIFT_LAP_MS, FLASH_MS, THROW_MS, RING_MS, GHOST_MS,
  TRAIL_STEPS,
  turingMotionOf, turingMoves, seedDemoAt, driftChanceAt, driftDemoAt, demoPlays, trailOf, wrapped, flashAt, thrownAt, ringAt, ghostAt,
  changedSteps, valueText, lockOf,
} from '../src/CE_Application/utils/turingMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const BASE = [0.2, 0.8, 0.5, 1.0, 0.35, 0.65, 0.1, 0.9];

test('every setting is off by default, and a machine with none of it on draws as it always has', () => {
  assert.equal(turingMoves(turingMotionOf({})), false);
  assert.equal(turingMotionOf({ demo: 'chaos' }).demo, 'off');
  assert.equal(turingMoves(turingMotionOf({ demo: 'drift' })), true);
  assert.equal(turingMoves(turingMotionOf({ gateRing: 1 })), false, 'a switch is true or it is off');
  const fresh = createControl('Turing')._children.Turing;
  assert.equal(turingMoves(turingMotionOf(fresh)), false);
  for (const key of [...TURING_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(TURING_DEMOS, ['off', 'seed', 'drift']);
});

test('the Seed demo\'s hand draws a new shape across the register from the left, then lets it play', () => {
  const start = seedDemoAt(0, BASE, 8);
  assert.deepEqual(start.steps, BASE, 'the register as it was');
  assert.ok(start.pen && start.pen.x === 0);
  const half = seedDemoAt(SEED_DRAW_MS / 2, BASE, 8);
  assert.deepEqual(half.steps.slice(4), BASE.slice(4), 'the right half not reached yet');
  assert.notDeepEqual(half.steps.slice(0, 4), BASE.slice(0, 4), 'the left half drawn');
  const done = seedDemoAt(SEED_DRAW_MS + 10, BASE, 8);
  assert.equal(done.pen, null, 'let go');
  assert.ok(done.steps.every((v) => v >= 0 && v <= 1) && done.steps.length === 8);
  const next = seedDemoAt(SEED_SLOT_MS + SEED_DRAW_MS + 10, BASE, 8);
  assert.notDeepEqual(next.steps, done.steps, 'a new shape the next time');
  assert.deepEqual(seedDemoAt(SEED_SLOT_MS + 1, BASE, 8).steps, done.steps, 'drawn over the last one');
});

test('the Drift demo evolves from locked to wild and back, the same every time for the same moment', () => {
  assert.equal(driftChanceAt(0), 0);
  assert.ok(Math.abs(driftChanceAt(DRIFT_LAP_MS / 2) - 1) < 1e-9);
  const early = driftDemoAt(100, BASE, 8, 3);
  assert.deepEqual(early.steps, BASE, 'locked at first: nothing changed yet');
  const a = driftDemoAt(DRIFT_LAP_MS / 2, BASE, 8, 3);
  const b = driftDemoAt(DRIFT_LAP_MS / 2, BASE, 8, 3);
  assert.deepEqual(a, b, 'the same moment, the same register');
  assert.ok(changedSteps(BASE, a.steps).length >= 6, 'wild by halfway');
  assert.ok(a.steps.every((v) => v >= 0 && v <= 1));
  let flips = 0;
  for (let t = 0; t < DRIFT_LAP_MS; t += 1000 / 3) flips += changedSteps(driftDemoAt(t, BASE, 8, 3).steps, driftDemoAt(t + 1000 / 3, BASE, 8, 3).steps).length;
  assert.ok(flips > 8 && flips < 36, `${flips} steps changed over a lap, at most one a step`);
});

test('a hand on the bars takes the Demo over, and it draws again a while after the hand lets go', () => {
  assert.equal(demoPlays(5000, -1), true);
  assert.equal(demoPlays(5000, -1, true), false);
  assert.equal(demoPlays(5000, 4000), false);
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('the head: the steps it just left, round the loop, and the seam as it comes round', () => {
  assert.deepEqual(trailOf(5, 8), [4, 3, 2]);
  assert.deepEqual(trailOf(1, 8), [0, 7, 6], 'round the seam');
  assert.equal(trailOf(0, 2).length, 1, 'never more than there are other steps');
  assert.equal(TRAIL_STEPS, 3);
  assert.equal(wrapped(7, 0), true);
  assert.equal(wrapped(3, 4), false);
});

test('a flash, a value thrown, a ring, a ghost fading; the steps that changed; the lock', () => {
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.ok(flashAt(500, 1000) > 0, 'over a longer time when asked');
  const t = thrownAt(10);
  assert.ok(t.a === 1 && thrownAt(THROW_MS * 0.8).dy < t.dy);
  assert.equal(thrownAt(THROW_MS), null);
  const r0 = ringAt(10);
  const r1 = ringAt(RING_MS * 0.8);
  assert.ok(r1.r > r0.r && r1.a < r0.a);
  assert.equal(ringAt(RING_MS), null);
  assert.equal(ghostAt(0), 1);
  assert.equal(ghostAt(GHOST_MS), 0);
  assert.deepEqual(changedSteps([0.1, 0.5, 0.9], [0.1, 0.6, 0.9]), [1]);
  assert.deepEqual(changedSteps([], [0.5]), [], 'nothing changed from nothing');
  assert.deepEqual([0.234, 1, 0].map(valueText), ['23', '100', '0']);
  assert.deepEqual(lockOf(0), { locked: 1, shut: true });
  assert.deepEqual(lockOf(0.25), { locked: 0.75, shut: false });
});
