// crossfaderMotion.test.js — the Crossfader's motion as numbers (utils/crossfaderMotion.js): where it
// rests, the Demo's paths and how a hand takes them over, the lift, the snap, the settle, the trail,
// a cut at an end, the words. What it draws is held in a browser by browser-checks/crossfaderShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  XFADE_DEMOS, XFADE_READOUTS, XFADE_MOTION_SWITCHES, LIFT_MS, LIFT_SCALE, SNAP_MS, SETTLE_MS, TRAIL_MS, TRAIL_STEP, TRAIL_MAX, CUT_MS, THROW_MS,
  DEMO_RESUME_MS, DEMO_BLEND_MS, crossfaderMotionOf, crossfaderMoves, crossfaderRest, demoValue, demoShown, liftScale,
  snappedIn, snapAt, settleOffset, trailOf, reachedEnd, cutAt, thrownAt, decibelText, readoutText,
} from '../src/CE_Application/utils/crossfaderMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

test('every setting is off by default, and a fader with none of it on draws as it always has', () => {
  const motion = crossfaderMotionOf({});
  assert.equal(crossfaderMoves(motion), false);
  assert.deepEqual([motion.readout, motion.demo], ['off', 'off']);
  assert.equal(crossfaderMotionOf({ demo: 'scratch', readout: 'volts' }).demo, 'off', 'an unknown word is the default');
  assert.equal(crossfaderMoves(crossfaderMotionOf({ readout: 'percent' })), true);
  assert.equal(crossfaderMoves(crossfaderMotionOf({ cutFlash: true })), true);
  const fresh = createControl('Crossfader')._children.Crossfader;
  assert.equal(crossfaderMoves(crossfaderMotionOf(fresh)), false);
  for (const key of [...XFADE_MOTION_SWITCHES, 'readout', 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(XFADE_DEMOS, ['off', 'sweep', 'cuts', 'drift']);
  assert.deepEqual(XFADE_READOUTS, ['off', 'percent', 'decibels']);
});

test('it rests where its spring takes it, or nowhere', () => {
  assert.equal(crossfaderRest(createControl('Crossfader')._children.Crossfader), null, 'a fader latches by default');
  assert.equal(crossfaderRest({ returnMode: 'center' }), 0.5);
  assert.equal(crossfaderRest({ returnMode: 'max' }), 1);
  assert.equal(crossfaderRest({ returnMode: 'rest', returnValue: 0.2 }), 0.2);
});

test('the Demo\'s paths stay on the fader: a sweep end to end, cuts slammed between the ends, a drift that never reaches one', () => {
  for (const kind of ['sweep', 'cuts', 'drift']) {
    for (let t = 0; t < 12000; t += 17) { const v = demoValue(kind, t); assert.ok(v >= 0 && v <= 1, `${kind} at ${t}: ${v}`); }
  }
  const sweep = Array.from({ length: 400 }, (_, i) => demoValue('sweep', i * 13));
  assert.ok(sweep.includes(0) && sweep.includes(1), 'rests at each end');
  const cuts = Array.from({ length: 800 }, (_, i) => demoValue('cuts', i * 5));
  const between = cuts.filter((v) => v > 0.05 && v < 0.95).length;
  assert.ok(between / cuts.length < 0.1, `cuts are quick: ${between} of ${cuts.length} samples between the ends`);
  assert.ok(cuts.filter((v) => v === 1).length > 100 && cuts.filter((v) => v === 0).length > 100);
  const drift = Array.from({ length: 400 }, (_, i) => demoValue('drift', i * 50));
  assert.ok(drift.every((v) => v > 0.2 && v < 0.8) && Math.max(...drift) - Math.min(...drift) > 0.3, 'about the centre');
  assert.equal(demoValue('off', 100), null);
});

test('a hand takes the Demo over; let go, it waits, then eases back in from where the handle is', () => {
  assert.equal(demoShown('sweep', 5000, 0, { held: true }), null);
  assert.equal(demoShown('sweep', 5000, 0), demoValue('sweep', 5000));
  assert.equal(demoShown('sweep', 5000, 0, { releasedAt: 4000, from: 0.5 }), null);
  assert.ok(near(demoShown('drift', 4000 + DEMO_RESUME_MS, 0, { releasedAt: 4000, from: 0.2 }), 0.2));
  const t = 4000 + DEMO_RESUME_MS + DEMO_BLEND_MS + 1;
  assert.ok(near(demoShown('drift', t, 0, { releasedAt: 4000, from: 0.2 }), demoValue('drift', t)));
});

test('the lift, the snap through the centre, the settle: each in its time, and over', () => {
  assert.ok(near(liftScale(LIFT_MS, true), LIFT_SCALE) && near(liftScale(LIFT_MS, false), 1));
  assert.ok(liftScale(LIFT_MS / 2, true) > 1 && liftScale(LIFT_MS / 2, true) < LIFT_SCALE);
  assert.equal(snappedIn(0.4, 0.5), true, 'into the detent');
  assert.equal(snappedIn(0.6, 0.4), true, 'through it');
  assert.equal(snappedIn(0.5, 0.6), false, 'out of it');
  assert.equal(snappedIn(0.3, 0.4), false);
  assert.equal(snappedIn(null, 0.5), false);
  assert.equal(snapAt(0), 1);
  assert.equal(snapAt(SNAP_MS), 0);
  const shakes = Array.from({ length: 40 }, (_, i) => settleOffset((SETTLE_MS * i) / 40));
  assert.ok(Math.max(...shakes) > 1 && Math.min(...shakes) < -0.5, 'both ways');
  assert.equal(settleOffset(SETTLE_MS), null);
});

test('the trail, a cut at an end and a name thrown up', () => {
  const samples = Array.from({ length: 30 }, (_, i) => ({ v: i / 30, t: i * 16 }));
  const now = 29 * 16;
  const trail = trailOf(samples, now);
  assert.ok(trail.length >= 4 && trail.every((g) => g.a > 0 && g.a <= 0.5));
  assert.ok(trail.filter((g) => !g.fill).every((g) => samples.find((s) => s.v === g.v).t > now - TRAIL_MS), 'only the recent past');
  assert.ok(!trail.some((g) => g.v === samples.at(-1).v), 'not where it is now');
  // A cut: end to end between two frames. Its path is filled in, ghosts a step apart, none past the ends.
  const cut = trailOf([{ v: 0, t: 0 }, { v: 1, t: 18 }], 40);
  assert.ok(cut.length >= 10 && cut.length <= TRAIL_MAX, `${cut.length} ghosts`);
  assert.ok(cut.filter((g) => g.fill).every((g) => g.v > 0 && g.v < 1));
  assert.ok(cut.some((g) => !g.fill && g.v === 0), 'and the end it came from');
  assert.ok(Math.abs(cut[0].v - (1 - TRAIL_STEP)) < 1e-9, 'nearest the handle first');
  assert.equal(trailOf([{ v: 0.4, t: 0 }], 10).length, 0, 'a handle that has not moved leaves none');
  assert.equal(reachedEnd(0.5, 0), 'a');
  assert.equal(reachedEnd(0.5, 1), 'b');
  assert.equal(reachedEnd(1, 1), '', 'staying there is not reaching it');
  assert.equal(reachedEnd(0.5, 0.6), '');
  assert.equal(cutAt(0), 1);
  assert.equal(cutAt(CUT_MS), 0);
  assert.ok(thrownAt(THROW_MS / 2).dy < 0);
  assert.equal(thrownAt(THROW_MS), null);
});

test('the readout says the blend in percent, or each side\'s gain in decibels under its law', () => {
  assert.equal(readoutText('percent', 0.3), 'A 70 · B 30');
  assert.equal(readoutText('percent', 0.3, { labelA: 'Deck 1', labelB: 'Deck 2' }), 'Deck 1 70 · Deck 2 30');
  assert.equal(readoutText('decibels', 0.5), 'A −3.0 dB · B −3.0 dB', 'equal power: −3 dB each at the centre');
  assert.equal(readoutText('decibels', 0.5, { law: 'linear' }), 'A −6.0 dB · B −6.0 dB');
  assert.equal(readoutText('decibels', 0.5, { law: 'sharp' }), 'A 0.0 dB · B 0.0 dB');
  assert.equal(readoutText('decibels', 0), 'A 0.0 dB · B −∞ dB');
  assert.equal(readoutText('off', 0.3), '');
  assert.equal(decibelText(0.5), '−6.0 dB');
});
