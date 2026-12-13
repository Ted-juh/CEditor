// looperMotion.test.js — the Looper's motion as numbers (utils/looperMotion.js): the Demo's takes (drawn
// by a hand a lane at a time, or turning from shape to shape) and how a hand takes it over; the lap, the
// lamps and the trail; where a take turns and when the playhead passes it; a spark, a flash, a swap.
// What it draws is held in a browser by browser-checks/looperShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  LOOPER_DEMOS, LOOPER_MOTION_SWITCHES, DEMO_SHAPES, DEMO_RESUME_MS, DRAW_MS, DRAW_SLOT_MS, SHAPE_MS, SHAPE_MORPH_MS,
  FLASH_MS, SPARK_MS, SWAP_MS, TRAIL_SPAN, LAP_LAMPS,
  looperMotionOf, looperMoves, shapeValue, shapePoints, drawDemoAt, shapesDemoAt, demoPlays, lapped, flashAt, lampOf,
  trailSlices, turningPoints, passed, sparkAt, readoutText, recPulseAt, penStroke, swapAt, takesDiffer,
} from '../src/CE_Application/utils/looperMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;
const BASE = [[{ t: 0, v: 0.2 }, { t: 0.5, v: 0.8 }], [{ t: 0, v: 0.5 }, { t: 1, v: 0.5 }]];

test('every setting is off by default, and a looper with none of it on draws as it always has', () => {
  assert.equal(looperMoves(looperMotionOf({})), false);
  assert.equal(looperMotionOf({ demo: 'scribble' }).demo, 'off');
  assert.equal(looperMoves(looperMotionOf({ demo: 'draw' })), true);
  assert.equal(looperMoves(looperMotionOf({ readout: 1 })), false, 'a switch is true or it is off');
  const fresh = createControl('Looper')._children.Looper;
  assert.equal(looperMoves(looperMotionOf(fresh)), false);
  for (const key of [...LOOPER_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(LOOPER_DEMOS, ['off', 'draw', 'shapes']);
});

test('the Demo\'s shapes stay inside the lane, and each is a take across the loop', () => {
  for (const kind of DEMO_SHAPES) {
    for (let t = 0; t <= 1; t += 0.01) {
      const v = shapeValue(kind, t);
      assert.ok(v >= 0 && v <= 1, `${kind} at ${t}: ${v}`);
    }
    const pts = shapePoints(kind);
    assert.ok(pts.length > 10 && pts.every((p, i) => i === 0 || p.t > pts[i - 1].t), kind);
    assert.ok(pts.at(-1).t < 1, 'never at the seam itself');
  }
  assert.notEqual(shapeValue('sine', 0.25).toFixed(3), shapeValue('ramp', 0.25).toFixed(3));
});

test('the Draw demo\'s hand draws a lane at a time, lets go, and the take stays until it comes round again', () => {
  const start = drawDemoAt(0, 2, BASE);
  assert.deepEqual([start.lane, start.drawing], [0, true]);
  assert.deepEqual(start.takes, BASE, 'the lanes\' own takes until a take is drawn');
  assert.deepEqual(start.doneAt, [-1, -1]);
  const mid = drawDemoAt(DRAW_MS / 2, 2, BASE);
  assert.ok(near(mid.pen.t, 0.5) && mid.partial.length > 5 && mid.partial.every((p) => p.t <= 0.5 + 1e-9), 'drawn as far as the pen');
  const after = drawDemoAt(DRAW_MS + 10, 2, BASE);
  assert.equal(after.drawing, false);
  assert.equal(after.pen, null);
  assert.deepEqual(after.takes[0], shapePoints(DEMO_SHAPES[0]), 'its take let go');
  assert.deepEqual(after.before[0], BASE[0], 'and the one it replaced');
  assert.equal(after.doneAt[0], DRAW_MS);
  assert.deepEqual(after.takes[1], BASE[1], 'the other lane untouched');
  const second = drawDemoAt(DRAW_SLOT_MS + DRAW_MS / 2, 2, BASE);
  assert.deepEqual([second.lane, second.drawing], [1, true]);
  assert.deepEqual(second.takes[0], shapePoints(DEMO_SHAPES[0]), 'the first lane keeps its take while the second is drawn');
  const round = drawDemoAt(2 * DRAW_SLOT_MS + DRAW_MS + 1, 2, BASE);
  assert.deepEqual(round.takes[0], shapePoints(DEMO_SHAPES[2]), 'round again, a new shape');
  assert.deepEqual(round.before[0], shapePoints(DEMO_SHAPES[0]));
});

test('the Shapes demo turns each take into the next, smoothly, the lanes out of step', () => {
  const held = shapesDemoAt(100, 2);
  assert.equal(held.length, 2);
  assert.notDeepEqual(held[0].map((p) => p.v), held[1].map((p) => p.v));
  let last = shapesDemoAt(0, 1)[0];
  for (let t = 16; t < SHAPE_MS * 3; t += 16) {
    const now = shapesDemoAt(t, 1)[0];
    const step = Math.max(...now.map((p, i) => Math.abs(p.v - last[i].v)));
    assert.ok(step < 0.06, `${step.toFixed(3)} at ${t}: never a jump`);
    last = now;
  }
  const a = shapesDemoAt(SHAPE_MS - SHAPE_MORPH_MS - 10, 1)[0];
  const b = shapesDemoAt(SHAPE_MS + 10, 1)[0];
  assert.notDeepEqual(a.map((p) => p.v.toFixed(2)), b.map((p) => p.v.toFixed(2)), 'and it does turn');
});

test('a hand that records takes the Demo over, and it draws again a while after the hand lets go', () => {
  assert.equal(demoPlays(5000, -1), true);
  assert.equal(demoPlays(5000, -1, true), false, 'recording');
  assert.equal(demoPlays(5000, 4000), false, 'just let go');
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('the loop: a lap as it comes round, the flash fading, four lamps in turn, the trail behind the playhead', () => {
  assert.equal(lapped(0.97, 0.02), true);
  assert.equal(lapped(0.4, 0.45), false);
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.deepEqual([0, 1, 2, 3, 4, 5].map(lampOf), [0, 1, 2, 3, 0, 1]);
  assert.equal(LAP_LAMPS, 4);
  const mid = trailSlices(0.5);
  assert.equal(mid.length, 8);
  assert.ok(near(mid[0].t1, 0.5) && near(mid.at(-1).t0, 0.5 - TRAIL_SPAN), 'just behind the playhead');
  assert.ok(mid.every((s, i) => i === 0 || s.a < mid[i - 1].a), 'fading away from it');
  const seam = trailSlices(0.03);
  assert.ok(seam.every((s) => s.t0 >= 0 && s.t1 <= 1 && s.t1 > s.t0), 'round the seam to the loop\'s end');
  assert.ok(seam.some((s) => s.t1 === 1));
});

test('where a take turns, and when the playhead passes it, round the seam too', () => {
  const turns = turningPoints(shapePoints('sine'), 0);
  assert.equal(turns.length, 2, JSON.stringify(turns));
  assert.ok(Math.abs(turns[0].t - 0.25) < 0.03 && turns[0].v > 0.85, 'the peak');
  assert.ok(Math.abs(turns[1].t - 0.75) < 0.03 && turns[1].v < 0.15, 'the trough');
  assert.deepEqual(turningPoints([], 0), []);
  assert.ok(turningPoints(shapePoints('wander'), 0).length >= 4);
  assert.equal(passed(0.2, 0.3, 0.25), true);
  assert.equal(passed(0.2, 0.3, 0.35), false);
  assert.equal(passed(0.95, 0.05, 0.01), true, 'across the seam');
  assert.equal(passed(0.95, 0.05, 0.5), false);
  assert.equal(passed(0.3, 0.3, 0.3), false);
});

test('a spark grows and fades; the readout says two places; the rim pulses; the pen\'s last stroke; a swap', () => {
  const early = sparkAt(10);
  const late = sparkAt(SPARK_MS * 0.8);
  assert.ok(late.r > early.r && late.a < early.a);
  assert.equal(sparkAt(SPARK_MS), null);
  assert.deepEqual([0.625, 1.4, -1, 0].map(readoutText), ['0.63', '1.00', '0.00', '0.00']);
  const rim = [0, 200, 400, 600].map(recPulseAt);
  assert.ok(rim.every((v) => v >= 0 && v <= 1) && new Set(rim.map((v) => v.toFixed(2))).size > 2);
  const take = Array.from({ length: 30 }, (_, i) => ({ t: i / 30, v: 0.5 }));
  assert.deepEqual(penStroke(take, 5), take.slice(-5));
  assert.equal(penStroke([take[0]], 5).length, 1);
  const s0 = swapAt(0);
  const s1 = swapAt(SWAP_MS * 0.9);
  assert.ok(s0.ghost === 1 && s0.flash === 1 && s1.ghost < 0.1 && s1.flash < 0.1);
  assert.equal(swapAt(SWAP_MS), null);
  assert.equal(takesDiffer(BASE[0], BASE[0]), false);
  assert.equal(takesDiffer(BASE[0], BASE[0].map((p) => ({ ...p }))), false, 'the same points');
  assert.equal(takesDiffer(BASE[0], BASE[1]), true);
});
