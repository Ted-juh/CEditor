// The Harmoniser's motion as numbers (utils/harmoniserMotion.js; docs/design/component-presets.md, The
// Harmoniser): what its settings read as, what the Demos play, the bloom, the intervals, the arcs, the
// release, and when a key takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  HARMONISER_DEMOS, DEMO_MELODY, harmoniserMotionOf, harmoniserMoves, degreeNote, melodyAt, scaleAt, demoPlays, bloomAt, intervalName,
  thrownAt, arcPath, releaseAt, NOTE_MS, GAP_MS, DEGREE_MS, BLOOM_MS, BLOOM_STAGGER_MS, RELEASE_MS, THROW_MS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/harmoniserMotion.js';

const MAJOR = [0, 2, 4, 5, 7, 9, 11];
const MINOR = [0, 2, 3, 5, 7, 8, 10];

test('its settings: each switch true or false, a Demo a known word; none of it moves a harmoniser that has none', () => {
  assert.deepEqual(HARMONISER_DEMOS, ['off', 'melody', 'scale']);
  assert.equal(harmoniserMoves(harmoniserMotionOf({})), false);
  assert.equal(harmoniserMotionOf({ demo: 'arpeggio' }).demo, 'off');
  for (const key of ['bloom', 'arcs', 'nameThrown', 'intervals', 'keyGlow', 'releaseFade', 'noteNames']) {
    assert.ok(harmoniserMoves(harmoniserMotionOf({ [key]: true })), key);
  }
});

test('the Demos\' notes: scale degrees in the key, an octave up at degree seven', () => {
  assert.deepEqual([0, 2, 4, 7].map((d) => degreeNote(60, MAJOR, d)), [60, 64, 67, 72]);
  assert.equal(degreeNote(62, MINOR, 2), 65, 'D minor\'s third is F');
  assert.equal(degreeNote(60, [], 1), 62, 'no scale: major');
});

test('Melody: each note of the tune held, a breath between, round again', () => {
  assert.equal(melodyAt(0, 60, MAJOR).note, 60);
  assert.equal(melodyAt(NOTE_MS + 10, 60, MAJOR).note, null, 'a breath');
  const second = melodyAt(NOTE_MS + GAP_MS + 5, 60, MAJOR);
  assert.equal(second.note, degreeNote(60, MAJOR, DEMO_MELODY[1]));
  const lap = DEMO_MELODY.length * (NOTE_MS + GAP_MS);
  assert.equal(melodyAt(lap + 5, 60, MAJOR).note, 60, 'round again');
});

test('Scale: up an octave a degree at a time, then back down', () => {
  const notes = Array.from({ length: 15 }, (_, k) => scaleAt(k * DEGREE_MS + 5, 60, MAJOR).note);
  assert.deepEqual(notes.slice(0, 8), [60, 62, 64, 65, 67, 69, 71, 72]);
  assert.deepEqual(notes.slice(7, 15), [72, 71, 69, 67, 65, 64, 62, 60]);
});

test('a key down takes the Demo over, and two seconds after the last is let go the Demo plays again', () => {
  assert.equal(demoPlays(10, -1, true), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS - 1, 100), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS, 100), true);
});

test('Chord: the bloom outward from the played note; intervals named as a musician would; arcs bowed up', () => {
  assert.equal(bloomAt(0, 1), 0);
  assert.equal(bloomAt(BLOOM_MS, 1), 1);
  assert.ok(bloomAt(100, 1) > bloomAt(100, 3), 'nearer blooms sooner');
  assert.equal(bloomAt(BLOOM_STAGGER_MS * 2 - 1, 3), 0, 'the third waits its turn');
  assert.deepEqual([64, 63, 67, 70, 71, 72, 74, 77].map((n) => intervalName(60, n)), ['3', 'b3', '5', 'b7', '7', '8', '9', '11']);
  assert.equal(intervalName(60, 55), '-4');
  assert.match(arcPath(10, 50, 30, 12), /^M 10\.00 30\.00 Q 30\.00 6\.00 50\.00 30\.00$/);
  assert.ok(thrownAt(THROW_MS * 0.8).dy < thrownAt(10).dy);
  assert.equal(thrownAt(THROW_MS), null);
});

test('Keys: a released key fading over a moment, then gone', () => {
  assert.equal(releaseAt(0), 1);
  assert.ok(releaseAt(RELEASE_MS / 2) > 0 && releaseAt(RELEASE_MS / 2) < 1);
  assert.equal(releaseAt(RELEASE_MS), 0);
  assert.equal(releaseAt(-5), 0);
});
