// transportMotion.test.js — the Transport's motion as numbers (utils/transportMotion.js): the Demo's
// clock (its count-in, its bars, its loop) and how the real one takes its place; the beat's flash, the
// pendulum, the ring, the roll; the bar, the loop, the count-in's numbers; the tempo's pulse and the swing.
// What it draws is held in a browser by browser-checks/transportShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  TRANSPORT_DEMOS, TRANSPORT_MOTION_SWITCHES, RING_MS, ROLL_MS, THROW_MS, SWING_DEG, DEMO_RESUME_MS, DEMO_BARS,
  transportMotionOf, transportMoves, demoClockAt, demoRuns, beatPhase, beatOfBar, barOf, flashAt, pendulumAt, ringAt, rollAt,
  barShare, loopShare, countInNumber, thrownAt, tempoPulseAt, swungEighths, eighthAt,
} from '../src/CE_Application/utils/transportMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

test('every setting is off by default, and a transport with none of it on draws as it always has', () => {
  assert.equal(transportMoves(transportMotionOf({})), false);
  assert.equal(transportMotionOf({ demo: 'jog' }).demo, 'off');
  assert.equal(transportMoves(transportMotionOf({ demo: 'run' })), true);
  const fresh = createControl('Transport')._children.Transport;
  assert.equal(transportMoves(transportMotionOf(fresh)), false);
  for (const key of [...TRANSPORT_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(TRANSPORT_DEMOS, ['off', 'run', 'countin']);
});

test('the Demo\'s clock runs at the transport\'s tempo, through its loop, and counts in first when asked', () => {
  assert.deepEqual(demoClockAt('run', 1500, { bpm: 120 }), { running: true, countingIn: false, beats: 3, countLeft: 0 });
  assert.equal(demoClockAt('run', 9000, { bpm: 120, loop: { startBeats: 0, lengthBeats: 8 } }).beats, 18 % 8, 'folded into a two-bar loop');
  assert.equal(demoClockAt('run', 1000, { bpm: 120, loop: { startBeats: 4, lengthBeats: 8 } }).beats, 2, 'before the loop it runs on');
  const counting = demoClockAt('countin', 1000, { bpm: 120, perBar: 4, countInBars: 1 });
  assert.deepEqual(counting, { running: false, countingIn: true, beats: 0, countLeft: 2 });
  assert.equal(demoClockAt('countin', 2500, { bpm: 120, perBar: 4, countInBars: 1 }).beats, 1, 'then a beat into its first bar');
  assert.equal(demoClockAt('countin', 500, { bpm: 120, perBar: 4, countInBars: 0 }).countingIn, true, 'a bar of count-in where the transport has none');
  const lap = (4 + DEMO_BARS * 4) * 500;
  assert.equal(demoClockAt('countin', lap + 100, { bpm: 120, perBar: 4, countInBars: 1 }).countingIn, true, 'and counts in again after its bars');
  assert.equal(demoClockAt('off', 100), null);
});

test('the real clock takes the Demo\'s place, and it runs again a while after the real one stops', () => {
  assert.equal(demoRuns(5000, -1), true);
  assert.equal(demoRuns(5000, -1, true), false, 'running or counting in');
  assert.equal(demoRuns(5000, 4000), false, 'just stopped');
  assert.equal(demoRuns(4000 + DEMO_RESUME_MS, 4000), true);
});

test('the beat: where it is, a flash harder on the one, a pendulum end to end, a ring and a roll each bar', () => {
  assert.ok(near(beatPhase(5.25), 0.25));
  assert.equal(beatOfBar(5.5, 4), 1);
  assert.equal(barOf(9, 4), 2);
  assert.equal(flashAt(4, 4), 1, 'the downbeat');
  assert.ok(near(flashAt(5, 4), 0.55), 'a beat');
  assert.equal(flashAt(4.3, 4), 0, 'and gone between');
  assert.equal(pendulumAt(0), -SWING_DEG);
  assert.equal(pendulumAt(1), SWING_DEG);
  assert.ok(Math.abs(pendulumAt(0.5)) < 1e-9, 'upright between beats');
  const rings = Array.from({ length: 10 }, (_, i) => ringAt((RING_MS * i) / 10));
  assert.ok(rings.every((r, i) => i === 0 || (r.reach > rings[i - 1].reach && r.alpha < rings[i - 1].alpha)));
  assert.equal(ringAt(RING_MS), null);
  assert.deepEqual(rollAt(0), { inDy: 12, inA: 0, outDy: -0, outA: 1 });
  assert.equal(rollAt(ROLL_MS).inA, 1);
});

test('the position: through the bar, through the loop, and the count-in\'s numbers counting down', () => {
  assert.equal(barShare(6, 4), 0.5);
  assert.equal(barShare(8, 4), 0);
  assert.equal(loopShare(6, { startBeats: 4, lengthBeats: 8 }), 0.25);
  assert.equal(loopShare(2, { startBeats: 4, lengthBeats: 8 }), 0, 'before the loop');
  assert.deepEqual([4, 3.5, 3, 2.2, 1, 0.5].map((left) => countInNumber(left, 4)), [4, 4, 3, 3, 1, 1]);
  assert.deepEqual([8, 5, 4.5].map((left) => countInNumber(left, 4)), [4, 1, 1], 'two bars: four to one, twice');
  assert.equal(countInNumber(0, 4), 0);
  const t = thrownAt(THROW_MS / 3);
  assert.ok(t.dy < 0 && t.scale > 1);
  assert.equal(thrownAt(THROW_MS), null);
});

test('the tempo pulses on the beat, and the off-beats lean as late as the swing plays them', () => {
  assert.ok(tempoPulseAt(4) > 1.1);
  assert.equal(tempoPulseAt(4.5), 1);
  const straight = swungEighths(4, 0);
  assert.equal(straight.length, 8);
  assert.ok(near(straight[1].at, 0.125) && straight[1].off, 'straight: halfway');
  const swung = swungEighths(4, 1);
  assert.ok(near(swung[1].at, (2 / 3) / 4), 'full swing: a triplet');
  assert.ok(swung[1].at > straight[1].at && near(swung[2].at, 0.25), 'only the off-beats move');
  assert.equal(eighthAt(0.6, 4, 0), 1, 'straight, past halfway is the off-beat');
  assert.equal(eighthAt(0.6, 4, 1), 0, 'swung, not yet');
  assert.equal(eighthAt(5.7, 4, 1), 3, 'the second beat\'s off-beat, swung');
});
