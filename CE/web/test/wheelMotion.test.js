// wheelMotion.test.js — the pitch and mod wheels' motion as numbers (utils/wheelMotion.js): where a
// wheel rests, the Demo's paths and how a hand takes them over, the readout's words, the settle, the
// detent, the lift, the light, the ticks, the LEDs and the echoes. What it draws is held in a browser
// by browser-checks/wheelShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  WHEEL_DEMOS, WHEEL_READOUTS, DEMO_RESUME_MS, DEMO_BLEND_MS, SETTLE_MS, DETENT_MS, LIFT_MS, LIFT_SCALE, ECHO_MS, THROW_MS,
  wheelMotionOf, wheelMoves, wheelRest, bendOf, demoValue, demoShown, readoutText, settleOffset, crossedRest, detentAt,
  liftScale, bendLightAt, ticksFor, nearestTick, ledCount, ledLit, echoesOf, thrownAt,
} from '../src/CE_Application/utils/wheelMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

test('every setting is off by default, and a wheel with none of it on draws as it always has', () => {
  const motion = wheelMotionOf({});
  assert.equal(wheelMoves(motion), false);
  assert.deepEqual([motion.readoutUnit, motion.demo, motion.bendRange], ['plain', 'off', 2]);
  assert.equal(wheelMotionOf({ demo: 'wobble', readoutUnit: 'cents' }).demo, 'off', 'an unknown word is the default');
  assert.equal(wheelMotionOf({ bendRange: 99 }).bendRange, 48);
  assert.equal(wheelMoves(wheelMotionOf({ demo: 'swell' })), true);
  assert.equal(wheelMoves(wheelMotionOf({ readoutUnit: 'midi' })), true);
  for (const type of ['PitchWheel', 'ModWheel', 'Ribbon']) {
    const fresh = createControl(type)._children.Ribbon;
    assert.equal(wheelMoves(wheelMotionOf(fresh)), false, type);
    for (const key of Object.keys(motion)) assert.ok(key in fresh, `${type}: ${key} is in the section`);
  }
  assert.deepEqual(WHEEL_DEMOS, ['off', 'vibrato', 'swell', 'sweep', 'tap'], 'tap the touch strip\'s (test/stripMotion.test.js)');
  assert.deepEqual(WHEEL_READOUTS, ['plain', 'semitones', 'midi']);
});

test('a wheel rests where its spring takes it: the pitch wheel at the centre, the mod wheel nowhere', () => {
  assert.equal(wheelRest(createControl('PitchWheel')._children.Ribbon), 0.5);
  assert.equal(wheelRest(createControl('ModWheel')._children.Ribbon), null);
  assert.equal(wheelRest({ returnMode: 'min' }), 0);
  assert.equal(wheelRest({ returnMode: 'rest', returnValue: 0.3 }), 0.3);
  assert.equal(wheelRest({ returnToCenter: true }), 0.5, 'the old spelling still springs');
  assert.equal(bendOf(0.75, true), 0.5);
  assert.equal(bendOf(0.25, true), -0.5);
  assert.equal(bendOf(0.25, false), 0.25);
});

test('the Demo\'s paths stay on the wheel: a vibrato about the centre, a swell, a sweep up and back', () => {
  for (const kind of ['vibrato', 'swell', 'sweep']) {
    for (let t = 0; t < 12000; t += 23) { const v = demoValue(kind, t); assert.ok(v >= 0 && v <= 1, `${kind} at ${t}: ${v}`); }
  }
  const vib = Array.from({ length: 200 }, (_, i) => demoValue('vibrato', i * 12));
  assert.ok(Math.max(...vib) > 0.62 && Math.min(...vib) < 0.38 && vib.every((v) => Math.abs(v - 0.5) <= 0.221), 'about the centre');
  assert.ok(near(demoValue('swell', 0), 0) && near(demoValue('swell', 2000), 1));
  assert.ok(near(demoValue('sweep', 0), 0) && near(demoValue('sweep', 1500), 1) && near(demoValue('sweep', 3000), 0));
  assert.equal(demoValue('off', 100), null);
});

test('a hand takes the Demo over; let go, it waits, then eases back in from where the wheel is', () => {
  assert.equal(demoShown('swell', 5000, 0, { held: true }), null);
  assert.equal(demoShown('swell', 5000, 0), demoValue('swell', 5000));
  assert.equal(demoShown('swell', 5000, 0, { releasedAt: 4000, from: 0.5 }), null, 'a second after: still the hand\'s');
  assert.ok(near(demoShown('swell', 4000 + DEMO_RESUME_MS, 0, { releasedAt: 4000, from: 0.2 }), 0.2), 'it starts where the wheel is');
  const t = 4000 + DEMO_RESUME_MS + DEMO_BLEND_MS + 1;
  assert.ok(near(demoShown('swell', t, 0, { releasedAt: 4000, from: 0.2 }), demoValue('swell', t)), 'then the path again');
  assert.equal(demoShown('off', 10, 0), null);
});

test('the readout says the value as set, in semitones of the bend range, or as MIDI does', () => {
  assert.equal(readoutText('plain', 0.75, { bipolar: true }), '0.50');
  assert.equal(readoutText('plain', 0.25, { bipolar: false, precision: 1 }), '0.3');
  assert.equal(readoutText('semitones', 0.5, { bendRange: 2 }), '0.0 st');
  assert.equal(readoutText('semitones', 0.85, { bendRange: 2 }), '+1.4 st');
  assert.equal(readoutText('semitones', 0, { bendRange: 12 }), '−12.0 st');
  assert.equal(readoutText('midi', 1, { bipolar: false }), '127');
  assert.equal(readoutText('midi', 0.5, { bipolar: false }), '64');
  assert.equal(readoutText('midi', 0, { bipolar: true }), '−8192');
  assert.equal(readoutText('midi', 1, { bipolar: true }), '+8191');
  assert.equal(readoutText('midi', 0.5, { bipolar: true }), '0');
});

test('settle, detent and lift: each in its time, and over', () => {
  const shakes = Array.from({ length: 40 }, (_, i) => settleOffset((SETTLE_MS * i) / 40));
  assert.ok(Math.max(...shakes) > 1 && Math.min(...shakes) < -0.5, 'both ways');
  assert.ok(Math.abs(shakes.at(-1)) < 0.5, 'dying away');
  assert.equal(settleOffset(SETTLE_MS), null);
  assert.equal(crossedRest(0.6, 0.4, 0.5), true);
  assert.equal(crossedRest(0.6, 0.5, 0.5), true, 'reaching it counts');
  assert.equal(crossedRest(0.5, 0.6, 0.5), false, 'leaving it does not');
  assert.equal(crossedRest(0.6, 0.55, 0.5), false);
  assert.equal(crossedRest(0.6, 0.4, null), false, 'a wheel with no rest has none to pass');
  assert.equal(detentAt(0), 1);
  assert.equal(detentAt(DETENT_MS), 0);
  assert.ok(near(liftScale(LIFT_MS, true), LIFT_SCALE) && near(liftScale(LIFT_MS, false), 1));
  assert.ok(liftScale(LIFT_MS / 2, true) > 1 && liftScale(LIFT_MS / 2, true) < LIFT_SCALE);
});

test('light, ticks, LEDs and echoes follow the value', () => {
  assert.equal(bendLightAt(0.5, true), 0);
  assert.equal(bendLightAt(1, true), 1);
  assert.equal(bendLightAt(0.5, false), 0.5);
  assert.deepEqual(ticksFor(true, 2), [0, 0.25, 0.5, 0.75, 1], 'a semitone apart over ±2');
  assert.equal(ticksFor(false).length, 9, 'eighths');
  assert.equal(nearestTick(ticksFor(true, 2), 0.7), 3);
  assert.equal(ledCount(140), 20);
  const n = 10;
  assert.deepEqual(Array.from({ length: n }, (_, i) => ledLit(i, n, 0.33, false)), [true, true, true, false, false, false, false, false, false, false]);
  assert.deepEqual(Array.from({ length: n }, (_, i) => ledLit(i, n, 0.8, true)).map(Number), [0, 0, 0, 0, 0, 1, 1, 1, 0, 0], 'from the centre up');
  assert.deepEqual(Array.from({ length: n }, (_, i) => ledLit(i, n, 0.2, true)).map(Number), [0, 0, 1, 1, 1, 0, 0, 0, 0, 0], 'from the centre down');
  const samples = Array.from({ length: 20 }, (_, i) => ({ v: i / 20, t: i * 20 }));
  const echoes = echoesOf(samples, 400);
  assert.ok(echoes.length >= 4 && echoes.every((e) => e.a > 0 && e.a < 1));
  assert.ok(echoes.every((e) => samples.find((s) => s.v === e.v).t >= 400 - ECHO_MS));
  assert.equal(thrownAt(THROW_MS), null);
  assert.ok(thrownAt(THROW_MS / 4).dy < 0);
});
