// chordArpMotion.test.js — the Chord Pad's and the Arp's motion as numbers (utils/chordArpMotion.js): a
// chord's bloom, its keys in strum order, the needle, the lines; the progression the Demo plays and
// how a hand takes it over; the Arp's walk, glide, comet, pop and gate; the words. What they draw is held
// in a browser by browser-checks/chordArpShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  CHORD_DEMOS, ARP_DEMOS, CHORD_MOTION_SWITCHES, ARP_MOTION_SWITCHES, BLOOM_MS, STRUM_STEP_MS, KEY_FLASH_MS, NEEDLE_MS,
  LINES_MS, THROW_MS, POP_MS, DEMO_RESUME_MS, chordMotionOf, chordMoves, arpMotionOf, arpMoves, bloomAt, strumKeyAt,
  needleAngle, needleAt, linesAt, progressionNumerals, progressionPads, progressionBarMs, progressionAt, chordDemoPlays,
  arpDemoStepAt, arpGlideAt, arpCometAlpha, arpPopAt, gateLightAt, thrownAt,
} from '../src/CE_Application/utils/chordArpMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { wheelSlots, chordPadPads } from '../src/CE_Application/utils/chordPadLayout.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

test('every setting is off by default, and a pad or an arp with none of it on draws as it always has', () => {
  assert.equal(chordMoves(chordMotionOf({})), false);
  assert.equal(arpMoves(arpMotionOf({})), false);
  assert.equal(chordMotionOf({ demo: 'jam' }).demo, 'off');
  assert.equal(arpMotionOf({ demo: 'run' }).demo, 'off');
  assert.equal(chordMoves(chordMotionOf({ demo: 'progression' })), true);
  assert.equal(arpMoves(arpMotionOf({ comet: true })), true);
  const pad = createControl('ChordPad')._children.ChordPad;
  const arp = createControl('Arp')._children.Arp;
  assert.equal(chordMoves(chordMotionOf(pad)), false);
  assert.equal(arpMoves(arpMotionOf(arp)), false);
  for (const key of [...CHORD_MOTION_SWITCHES, 'demo']) assert.ok(key in pad, `ChordPad.${key} is in the section`);
  for (const key of [...ARP_MOTION_SWITCHES, 'demo']) assert.ok(key in arp, `Arp.${key} is in the section`);
  assert.deepEqual(CHORD_DEMOS, ['off', 'progression']);
  assert.deepEqual(ARP_DEMOS, ['off', 'walk']);
});

test('a chord taken: a bloom that spreads and fades, its keys low to high at the strum, a needle the short way round, lines drawn out', () => {
  const blooms = Array.from({ length: 10 }, (_, i) => bloomAt((BLOOM_MS * i) / 10));
  assert.ok(blooms.every((b, i) => i === 0 || (b.reach > blooms[i - 1].reach && b.alpha < blooms[i - 1].alpha)));
  assert.equal(bloomAt(BLOOM_MS), null);
  assert.deepEqual(strumKeyAt(0, 0), { lit: true, flash: 1 });
  assert.equal(strumKeyAt(STRUM_STEP_MS - 1, 1).lit, false, 'the second key waits a step');
  assert.equal(strumKeyAt(STRUM_STEP_MS, 1).lit, true);
  assert.equal(strumKeyAt(150, 1, 200).lit, false, 'the pad\'s own strum, where it is slower');
  assert.equal(strumKeyAt(STRUM_STEP_MS * 2 + KEY_FLASH_MS, 2).flash, 0, 'the flash over, the key still lit');
  assert.equal(needleAngle(0), 0);
  assert.equal(needleAngle(11), 330);
  assert.equal(needleAngle(13), 30);
  assert.ok(near(needleAt(330, 30, NEEDLE_MS), 390), 'from 330 to 30 the short way: through 0');
  assert.ok(needleAt(330, 30, NEEDLE_MS / 2) > 330);
  assert.ok(near(needleAt(30, 330, NEEDLE_MS), -30), 'and back from 30 to 330 the short way: to -30, the same place');
  assert.equal(linesAt(0), 0);
  assert.equal(linesAt(LINES_MS), 1);
});

test('the progression: I–V–vi–IV in a major key, i–♭VI–♭III–♭VII in a minor one, found on the wheel and on the grid', () => {
  assert.deepEqual(progressionNumerals('major'), ['I', 'V', 'vi', 'IV']);
  assert.deepEqual(progressionNumerals('minor'), ['i', '♭VI', '♭III', '♭VII']);
  const pad = createControl('ChordPad');
  const wheel = wheelSlots(pad).flatMap((s) => [s.major, s.minor]);
  assert.deepEqual(progressionPads(wheel, 'major').map((c) => c.name), ['C', 'G', 'Am', 'F']);
  pad._children.ChordPad.layout = 'grid';
  assert.deepEqual(progressionPads(chordPadPads(pad), 'major').map((c) => c.name), ['C', 'G', 'Am', 'F']);
  Object.assign(pad._children.ChordPad, { key: 9, scale: 'minor' });
  assert.deepEqual(progressionPads(chordPadPads(pad), 'minor').map((c) => c.name), ['Am', 'F', 'C', 'G']);
  assert.equal(progressionPads([{ id: 'x', roman: 'II', inKey: true }], 'major').length, 4, 'a numeral missing: the in-key chords in turn');
  const bar = progressionBarMs();
  assert.equal(progressionAt(0), 0);
  assert.equal(progressionAt(bar * 1.5), 1);
  assert.equal(progressionAt(bar * 0.95), -1, 'let go just before the next');
  assert.equal(progressionAt(bar * 4.2), 0, 'and round again');
});

test('a hand takes the Chord Pad\'s Demo over, and it plays again a while after the hand lets go', () => {
  assert.equal(chordDemoPlays(5000, -1), true);
  assert.equal(chordDemoPlays(5000, -1, true), false);
  assert.equal(chordDemoPlays(5000, 4000), false);
  assert.equal(chordDemoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('the Arp walks: a step at its rate, gliding to a neighbour, a comet behind, a pop, a note lit for its gate', () => {
  assert.deepEqual(arpDemoStepAt(0, 8, 6), { step: 0, count: 0 });
  assert.deepEqual(arpDemoStepAt(1000, 8, 6), { step: 6, count: 6 });
  assert.equal(arpDemoStepAt(10000, 8, 6).step, 60 % 8);
  assert.equal(arpGlideAt(2, 3, 0, 160), 2);
  assert.ok(arpGlideAt(2, 3, 40, 160) > 2 && arpGlideAt(2, 3, 40, 160) < 3);
  assert.equal(arpGlideAt(7, 0, 10, 160), 0, 'a wrap is drawn at once');
  assert.equal(arpCometAlpha(0, 160), 1);
  assert.equal(arpCometAlpha(160 * 4, 160), 0);
  assert.ok(arpPopAt(POP_MS / 2) > 1.1);
  assert.equal(arpPopAt(POP_MS), 1);
  assert.equal(gateLightAt(50, 160, 0.6), 1, 'lit while the gate holds');
  assert.ok(gateLightAt(160 * 0.6 + 60, 160, 0.6) < 1, 'then let go');
  assert.equal(gateLightAt(160 * 0.6 + 200, 160, 0.6), 0);
  assert.ok(thrownAt(THROW_MS / 2).dy < 0);
  assert.equal(thrownAt(THROW_MS), null);
});
