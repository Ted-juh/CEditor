// The Phrase's motion as numbers (utils/phraseMotion.js; docs/design/component-presets.md, The Phrase):
// what its settings read as, the Demos' patterns and head, the trail behind the head, the contour, the
// bars, the velocities, and when a hand takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  PHRASE_DEMOS, DEMO_MELODIES, phraseMotionOf, phraseMoves, composeAt, shiftAt, shiftedPattern, demoHeadAt, demoPlays, trailOf,
  flashAt, thrownAt, contourOf, onBar, velocityShare, PAINT_MS, LISTEN_MS, SHIFT_MS, SHIFTS, DEMO_RESUME_MS, THROW_MS, FLASH_MS,
} from '../src/CE_Application/utils/phraseMotion.js';

test('its settings: each switch true or false, a Demo a known word; none of it moves a phrase that has none', () => {
  assert.deepEqual(PHRASE_DEMOS, ['off', 'compose', 'transpose']);
  assert.equal(phraseMoves(phraseMotionOf({})), false);
  assert.equal(phraseMotionOf({ demo: 'improvise' }).demo, 'off');
  for (const key of ['columnGlow', 'noteFlash', 'headTrail', 'noteThrown', 'contour', 'rowLight', 'barFlash', 'velocityBars']) {
    assert.ok(phraseMoves(phraseMotionOf({ [key]: true })), key);
  }
});

test('Compose: a hand paints a melody a note at a time, it plays a while, then the next melody', () => {
  const first = DEMO_MELODIES[0];
  assert.equal(Object.keys(composeAt(0).pattern).length, 1);
  assert.deepEqual(composeAt(0).hand, { step: first[0][0], row: first[0][1] });
  assert.equal(Object.keys(composeAt(PAINT_MS * 3 + 10).pattern).length, 4, 'a note every PAINT_MS');
  const done = composeAt(first.length * PAINT_MS + 100);
  assert.equal(Object.keys(done.pattern).length, first.length);
  assert.equal(done.hand, null, 'painted: the hand away, the melody plays');
  const next = composeAt(first.length * PAINT_MS + LISTEN_MS + 10);
  assert.equal(next.melody, 1);
  assert.equal(Object.keys(next.pattern).length, 1, 'then the next, from its first note');
  const small = composeAt(first.length * PAINT_MS + 100, 8, 4);
  assert.ok(Object.keys(small.pattern).every((k) => { const [s, r] = k.split(':').map(Number); return s < 8 && r < 4; }), 'fitted to a smaller grid');
});

test('Transpose: the pattern moved a degree at a time, up and back down, its notes off the grid left out', () => {
  assert.deepEqual(Array.from({ length: SHIFTS.length }, (_, k) => shiftAt(k * SHIFT_MS + 5)), [...SHIFTS]);
  assert.deepEqual(shiftedPattern({ '0:0': { a: 1 }, '3:7': { b: 2 } }, 1, 8), { '0:1': { a: 1 } }, 'up one; the top row\'s note off the grid');
  assert.deepEqual(shiftedPattern({ '0:0': {}, '2:3': {} }, -1, 8), { '2:2': {} });
});

test('a stopped phrase\'s Demo walks a head of its own; a hand painting takes the Demo over for a while', () => {
  assert.equal(demoHeadAt(0, 16, 8), 0);
  assert.equal(demoHeadAt(1000, 16, 8), 8);
  assert.equal(demoHeadAt(2125, 16, 8), 1, 'round again');
  assert.equal(demoPlays(10, -1, true), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS - 1, 100), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS, 100), true);
});

test('Play: the columns just played, nearest first, round the loop; a flash and a thrown name, each over', () => {
  assert.deepEqual(trailOf(5, 16), [4, 3, 2]);
  assert.deepEqual(trailOf(1, 16), [0, 15, 14]);
  assert.deepEqual(trailOf(0, 2), [1]);
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.ok(thrownAt(THROW_MS * 0.8).dy < thrownAt(10).dy);
  assert.equal(thrownAt(THROW_MS), null);
});

test('Shape: the contour through each step\'s highest note, in time; a bar every N steps; velocity as a share', () => {
  assert.deepEqual(contourOf({ '4:2': {}, '0:1': {}, '0:5': {}, '20:1': {} }, 16), [{ step: 0, row: 5 }, { step: 4, row: 2 }]);
  assert.deepEqual([0, 3, 4, 8, -1].map((s) => onBar(s, 4)), [true, false, true, true, false]);
  assert.equal(velocityShare({ velocity: 127 }), 1);
  assert.ok(Math.abs(velocityShare({ velocity: null }, 100) - 100 / 127) < 1e-9, 'none: the phrase\'s own');
  assert.equal(velocityShare({ velocity: 1 }), 0.1, 'never vanishing');
});
