// noteRibbonMotion.test.js — the Note Ribbon's motion as numbers (utils/noteRibbonMotion.js): where the
// Demo's finger is on the strip's own zones, how a hand takes it over, the glow, the trail, the ring,
// the lift, the words, the interval and the scale's degrees. What it draws is held in a browser by
// browser-checks/noteRibbonShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  RIBBON_DEMOS, RIBBON_MOTION_SWITCHES, GLOW_FADE_MS, TRAIL_MS, RIPPLE_MS, LIFT_MS, LIFT_SCALE, THROW_MS, INTERVAL_MS,
  AFTERGLOW_MS, PULL_MS, DEMO_RESUME_MS, ribbonMotionOf, ribbonMoves, demoTouchAt, demoPlays, glowFadeAt, trailOf, rippleAt,
  liftScale, thrownAt, intervalAt, afterglowAt, pullAt, intervalText, scaleDegreeOf,
} from '../src/CE_Application/utils/noteRibbonMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { ribbonZones, ribbonRange, pitchAt } from '../src/CE_Application/utils/noteRibbonLayout.js';
import { SCALES } from '../src/CE_Application/utils/chordPadLayout.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;
const strip = (fields = {}) => { const c = createControl('NoteRibbon'); Object.assign(c._children.NoteRibbon, fields); return c; };

test('every setting is off by default, and a strip with none of it on draws as it always has', () => {
  assert.equal(ribbonMoves(ribbonMotionOf({})), false);
  assert.equal(ribbonMotionOf({ demo: 'solo' }).demo, 'off');
  assert.equal(ribbonMoves(ribbonMotionOf({ demo: 'glide' })), true);
  const fresh = createControl('NoteRibbon')._children.NoteRibbon;
  assert.equal(ribbonMoves(ribbonMotionOf(fresh)), false);
  for (const key of [...RIBBON_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(RIBBON_DEMOS, ['off', 'melody', 'glide', 'arpeggio']);
});

test('the Demo\'s finger plays the strip\'s own zones: a melody and an arpeggio in its key, lifted between notes', () => {
  const c = strip();
  const zones = ribbonZones(c);
  const notes = new Set();
  let lifted = 0;
  for (let t = 0; t < 12000; t += 37) {
    const touch = demoTouchAt('melody', t, zones);
    if (!touch) { lifted += 1; continue; }
    const zone = zones.find((z) => z.note === touch.note);
    assert.ok(zone, `${touch.note} is a zone of the strip`);
    assert.ok(near(touch.t, (zone.index + 0.5) / zones.length), 'the middle of its zone');
    notes.add(touch.note);
  }
  assert.ok(notes.size >= 5 && lifted > 10, `${notes.size} notes, lifted ${lifted} times`);
  const arp = new Set();
  for (let t = 0; t < 4000; t += 23) { const touch = demoTouchAt('arpeggio', t, zones); if (touch) arp.add(touch.note % 12); }
  assert.ok([...arp].every((pc) => [0, 4, 7, 9].includes(pc)) && [0, 4, 7].every((pc) => arp.has(pc)), `the chord's tones, and the sixth the walk passes: ${[...arp].join(' ')}`);
  const minor = strip({ key: 9, scale: 'minor' });
  const minorZones = ribbonZones(minor);
  for (let t = 0; t < 6000; t += 41) {
    const touch = demoTouchAt('melody', t, minorZones);
    if (touch) assert.ok(SCALES.minor.includes(((touch.note - 9) % 12 + 12) % 12), `${touch.note} is in A minor`);
  }
  assert.equal(demoTouchAt('melody', 0, []), null);
});

test('the glide never lifts, rises to a vibrato near the top and comes back; on a gliding strip it bends between the notes', () => {
  const c = strip({ mode: 'glide' });
  const zones = ribbonZones(c);
  const range = ribbonRange(c);
  const along = [];
  for (let t = 0; t < 6400; t += 40) {
    const touch = demoTouchAt('glide', t, zones, { glide: true, range });
    assert.ok(touch, `down at ${t}`);
    assert.ok(near(touch.pitch, pitchAt(c, touch.t), 1e-6), 'its pitch is the strip\'s at its place');
    along.push(touch.t);
  }
  assert.ok(Math.max(...along) > 0.8 && Math.min(...along) < 0.1);
  const steps = along.slice(1).map((t, i) => Math.abs(t - along[i]));
  assert.ok(Math.max(...steps) < 0.04 && new Set(along.map((t) => t.toFixed(3))).size > 60, `continuous, never a jump of a zone: the biggest step ${Math.max(...steps).toFixed(3)}`);
});

test('a hand takes the Demo over, and it plays again a while after the hand lets go', () => {
  assert.equal(demoPlays(5000, -1), true);
  assert.equal(demoPlays(5000, -1, true), false);
  assert.equal(demoPlays(5000, 4000), false);
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('the touch: a glow that fades, a trail behind, a ring that spreads, a lift, a pull to the middle', () => {
  assert.equal(glowFadeAt(0), 1);
  assert.equal(glowFadeAt(GLOW_FADE_MS), 0);
  const samples = Array.from({ length: 30 }, (_, i) => ({ t: i / 30, at: i * 16 }));
  const trail = trailOf(samples, 29 * 16);
  assert.ok(trail.length >= 5 && trail.every((d) => d.a > 0 && d.a <= 0.6));
  assert.ok(!trail.some((d) => d.t === samples.at(-1).t), 'not where it is now');
  assert.ok(trail.every((d) => samples.find((s) => s.t === d.t).at > 29 * 16 - TRAIL_MS));
  const rings = Array.from({ length: 10 }, (_, i) => rippleAt((RIPPLE_MS * i) / 10));
  assert.ok(rings.every((r, i) => i === 0 || (r.reach > rings[i - 1].reach && r.alpha < rings[i - 1].alpha)));
  assert.equal(rippleAt(RIPPLE_MS), null);
  assert.ok(near(liftScale(LIFT_MS, true), LIFT_SCALE) && near(liftScale(LIFT_MS, false), 1));
  assert.equal(pullAt(0), 0);
  assert.equal(pullAt(PULL_MS), 1);
});

test('the words: a note thrown, the interval as a musician writes it, the scale\'s degrees; the afterglow', () => {
  assert.ok(thrownAt(THROW_MS / 2).dy < 0);
  assert.equal(thrownAt(THROW_MS), null);
  assert.equal(intervalAt(0), 1);
  assert.equal(intervalAt(INTERVAL_MS), 0);
  assert.equal(intervalText(60, 64), 'M3 ↑');
  assert.equal(intervalText(67, 60), 'P5 ↓');
  assert.equal(intervalText(60, 61), 'm2 ↑');
  assert.equal(intervalText(60, 66), 'TT ↑');
  assert.equal(intervalText(60, 72), 'P8 ↑');
  assert.equal(intervalText(60, 74), 'P8 + M2 ↑');
  assert.equal(intervalText(60, 60), 'P1');
  assert.equal(scaleDegreeOf(60, 0, SCALES.major), 1);
  assert.equal(scaleDegreeOf(67, 0, SCALES.major), 5);
  assert.equal(scaleDegreeOf(61, 0, SCALES.major), 0, 'not in the scale');
  assert.equal(scaleDegreeOf(72, 9, SCALES.minor), 3, 'C in A minor');
  assert.ok(afterglowAt(0) > 0.5);
  assert.equal(afterglowAt(AFTERGLOW_MS), 0);
});
