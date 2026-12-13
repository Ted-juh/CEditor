// drumPadMotion.test.js — the Drum Pads' motion as numbers (utils/drumPadMotion.js): what a strike
// draws over time, the light by how hard, how lately and how often, a choke, a roll and a flam, the
// words, and the Demo's grooves and how a hand takes them over. What it draws is held in a browser by
// browser-checks/drumPadShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  DRUM_DEMOS, DRUM_GROOVES, DRUM_MOTION_SWITCHES, FLASH_MS, RIPPLE_MS, PRESS_MS, SPLASH_MS, SPLASH_STEP_MS, SPLASH_REACH,
  AFTERGLOW_MS, HEAT_TAU_MS, SNUFF_MS, GRACE_MS, THROW_MS, TICKER_MS, DEMO_RESUME_MS, DEMO_GATE_MS, DEMO_RING_MS,
  drumMotionOf, drumMotionMoves, velocityShare, flashAt, rippleAt, pressAt, splashAt, padDistance, afterglowAt, heatAfter,
  heatStruck, snuffAt, rollFlashAt, graceAt, thrownAt, tickerAt, velocityText, demoPadFor, demoStepMs, demoPass,
  demoPassMs, demoStrikesBetween, demoPlays, newStrikes,
} from '../src/CE_Application/utils/drumPadMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { resolveDrumPads, chokedBy } from '../src/CE_Application/utils/drumPadLayout.js';

const GM = resolveDrumPads({});

test('every setting is off by default, and a grid with none of it on draws as it always has', () => {
  const motion = drumMotionOf({});
  assert.equal(drumMotionMoves(motion), false);
  assert.equal(motion.demo, 'off');
  assert.equal(drumMotionOf({ demo: 'samba' }).demo, 'off', 'an unknown groove is no groove');
  assert.equal(drumMotionMoves(drumMotionOf({ demo: 'rock' })), true);
  assert.equal(drumMotionMoves(drumMotionOf({ heat: true })), true);
  const fresh = createControl('DrumPads')._children.DrumPads;
  assert.equal(drumMotionMoves(drumMotionOf(fresh)), false);
  for (const key of [...DRUM_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(DRUM_DEMOS, ['off', 'rock', 'breakbeat', 'four']);
});

test('a strike: a flash that fades, a ring that spreads, a pad that sinks and springs back, each over', () => {
  assert.equal(flashAt(0), 1);
  assert.ok(flashAt(FLASH_MS / 2) > 0 && flashAt(FLASH_MS / 2) < 0.5);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.equal(flashAt(-5), 0, 'not before it is struck');
  const rings = Array.from({ length: 10 }, (_, i) => rippleAt((RIPPLE_MS * i) / 10));
  assert.ok(rings.every((r, i) => i === 0 || (r.reach > rings[i - 1].reach && r.alpha < rings[i - 1].alpha)), 'out and fainter');
  assert.equal(rippleAt(RIPPLE_MS), null);
  const press = Array.from({ length: 40 }, (_, i) => pressAt((PRESS_MS * i) / 40, 127));
  assert.ok(Math.min(...press) < 0.9, 'it sinks');
  assert.ok(Math.max(...press.slice(10)) > 1, 'and springs back past where it was');
  assert.equal(pressAt(PRESS_MS), 1);
  assert.ok(Math.min(...Array.from({ length: 40 }, (_, i) => pressAt((PRESS_MS * i) / 40, 10))) > Math.min(...press), 'softer, shallower');
});

test('the splash reaches the neighbours first and fades with distance; it never lights the pad struck', () => {
  const near = { x: 50, y: 0, w: 45, h: 45 };
  const from = { x: 0, y: 0, w: 45, h: 45 };
  assert.ok(Math.abs(padDistance(from, near, 5) - 1) < 1e-9);
  assert.equal(splashAt(100, 0), 0, 'the pad itself');
  assert.equal(splashAt(100, SPLASH_REACH + 0.1), 0, 'too far');
  assert.equal(splashAt(SPLASH_STEP_MS - 1, 1), 0, 'not there yet');
  assert.ok(splashAt(SPLASH_STEP_MS + 10, 1) > splashAt(SPLASH_STEP_MS * 1.5 + 10, 1.5), 'nearer, brighter');
  assert.equal(splashAt(SPLASH_STEP_MS + SPLASH_MS, 1), 0, 'and over');
});

test('light: as bright as it was struck, a glow after, heat that builds and cools', () => {
  assert.ok(Math.abs(velocityShare(127) - 1) < 1e-9);
  assert.ok(Math.abs(velocityShare(1) - 0.3) < 1e-9);
  assert.ok(velocityShare(64) > 0.3 && velocityShare(64) < 1);
  assert.ok(afterglowAt(0) > 0.5);
  assert.equal(afterglowAt(AFTERGLOW_MS), 0);
  assert.equal(afterglowAt(-100), 0, 'not before it is let go: the Demo\'s is set ahead');
  let level = 0;
  for (let i = 0; i < 4; i += 1) level = heatStruck(level, 100);
  assert.ok(level > 0.8 && level <= 1, `four strikes: ${level}`);
  assert.equal(heatStruck(1, 127), 1, 'never past full');
  assert.ok(heatStruck(0, 127) > heatStruck(0, 10), 'harder, warmer');
  assert.ok(Math.abs(heatAfter(0.9, HEAT_TAU_MS) - 0.9 / Math.E) < 1e-9, 'a third left after its time');
  assert.equal(heatAfter(0.5, 0), 0.5);
});

test('a choke pinches the pad out; a roll strobes, quicker when it rolls faster; a flam\'s ghost grows and fades', () => {
  const snuffs = Array.from({ length: 10 }, (_, i) => snuffAt((SNUFF_MS * i) / 10));
  assert.ok(snuffs.every((s, i) => i === 0 || s.size < snuffs[i - 1].size), 'smaller');
  assert.equal(snuffAt(SNUFF_MS), null);
  assert.ok(rollFlashAt(0, 200) > 0.8);
  assert.equal(rollFlashAt(60, 60), 0, 'over before the next restrike');
  assert.ok(rollFlashAt(60, 400) > 0, 'a slow roll strobes longer');
  const g = graceAt(GRACE_MS / 2);
  assert.ok(g.scale > 1 && g.alpha > 0 && g.alpha < 0.9);
  assert.equal(graceAt(GRACE_MS), null);
});

test('words thrown rise and fade; the ticker slides the new hit in and the last one out', () => {
  assert.ok(thrownAt(THROW_MS / 2).dy < 0);
  assert.equal(thrownAt(THROW_MS), null);
  assert.deepEqual(tickerAt(0), { inDy: 10, inA: 0, outDy: -0, outA: 1 });
  const done = tickerAt(TICKER_MS);
  assert.ok(Math.abs(done.inDy) < 1e-9 && done.inA === 1 && done.outA === 0);
  assert.equal(velocityText(99.6), '100');
  assert.equal(velocityText(400), '127');
});

test('the Demo finds its drums on the GM kit by note, and by place on a grid with none of them', () => {
  assert.equal(demoPadFor('kick', GM).note, 36);
  assert.equal(demoPadFor('snare', GM).note, 38);
  assert.equal(demoPadFor('closedHat', GM).note, 42);
  assert.equal(demoPadFor('openHat', GM).note, 46);
  assert.equal(demoPadFor('crash', GM).note, 49);
  const high = resolveDrumPads({ baseNote: 60, rows: 2, cols: 4 });
  assert.equal(demoPadFor('kick', high).index, 0);
  assert.equal(demoPadFor('openHat', high).index, 3);
  assert.equal(demoPadFor('ride', high), null, 'a part with no place is left out');
  assert.ok(demoPass('rock', high).every((s) => high.some((p) => p.id === s.pad)));
});

test('each groove is two bars round, with a roll, a flam, and an open hat a closed one cuts', () => {
  for (const kind of ['rock', 'breakbeat', 'four']) {
    const pass = demoPass(kind, GM);
    const step = demoStepMs(kind);
    assert.ok(Math.abs(demoPassMs(kind) - 32 * step) < 1e-9);
    assert.ok(pass.every((s, i) => i === 0 || s.at >= pass[i - 1].at), `${kind}: in time order`);
    assert.ok(pass.every((s) => s.at >= 0 && s.at < demoPassMs(kind)), `${kind}: inside its two bars`);
    assert.ok(pass.some((s) => s.kind === 'roll'), `${kind}: a roll`);
    assert.ok(pass.some((s) => s.kind === 'grace'), `${kind}: a flam`);
    assert.ok(pass.every((s) => s.velocity >= 1 && s.velocity <= 127 && s.x > 0.3 && s.x < 0.7 && s.y > 0.3 && s.y < 0.7));
    assert.ok(new Set(pass.filter((s) => s.kind === 'hit').map((s) => s.velocity)).size > 3, `${kind}: accents and ghosts`);
    const open = GM.find((p) => p.note === 46);
    const opens = pass.filter((s) => s.pad === open.id && s.kind === 'hit');
    assert.ok(opens.length && opens.every((s) => s.hold === DEMO_RING_MS), `${kind}: the open hat rings`);
    const cutters = chokedBy(GM, open).map((p) => p.id);
    assert.ok(opens.every((o) => pass.some((s) => cutters.includes(s.pad) && s.kind === 'hit' && s.at > o.at && s.at < o.at + DEMO_RING_MS)), `${kind}: and is cut`);
    const closed = pass.filter((s) => s.pad === GM.find((p) => p.note === 42).id && s.kind === 'hit');
    assert.ok(closed.every((s) => s.hold === DEMO_GATE_MS), `${kind}: the closed hat does not`);
  }
  assert.deepEqual(Object.keys(DRUM_GROOVES), ['rock', 'breakbeat', 'four']);
  assert.ok(DRUM_GROOVES.four.parts.kick.length === 8, 'four on the floor');
});

test('the Demo\'s strikes are found by time, round and round, each once', () => {
  const pass = demoPass('four', GM);
  const length = demoPassMs('four');
  const first = demoStrikesBetween('four', 0, length, pass);
  assert.equal(first.length, pass.length);
  const chunks = [];
  for (let t = 0; t < length * 2; t += 37) chunks.push(...demoStrikesBetween('four', t, Math.min(t + 37, length * 2), pass));
  assert.equal(chunks.length, pass.length * 2, 'frame by frame, each once, twice round');
  assert.ok(chunks.slice(pass.length).every((s, i) => Math.abs(s.at - (pass[i].at + length)) < 1e-9), 'the second time round a pass later');
  assert.deepEqual(demoStrikesBetween('four', 100, 100, pass), []);
  assert.deepEqual(demoStrikesBetween('off', 0, 1000, pass), []);
});

test('a hand takes the Demo over: not while held, nor for a while after the last strike', () => {
  assert.equal(demoPlays(5000, -Infinity), true);
  assert.equal(demoPlays(5000, -Infinity, true), false, 'held');
  assert.equal(demoPlays(5000, 4000), false, 'a second after');
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true, 'then it plays again');
});

test('only the strikes not drawn yet, in order', () => {
  const list = [{ seq: 3, pad: 'p1' }, { seq: 1, pad: 'p0' }, { seq: 2, pad: 'p2' }];
  assert.deepEqual(newStrikes(list, 1).map((s) => s.seq), [2, 3]);
  assert.deepEqual(newStrikes(list, 3), []);
  assert.deepEqual(newStrikes(undefined, 0), []);
});
