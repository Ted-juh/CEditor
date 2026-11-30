// The Setlist's motion as numbers (utils/setlistMotion.js; docs/design/component-presets.md, The Setlist):
// what its settings read as, where the Demos have the setlist, the highlight sliding, the scene up next,
// the progress and the beat, and when a hand takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  SETLIST_DEMOS, setlistMotionOf, setlistMoves, stepDemoAt, jumpDemoAt, demoPlays, slideY, flashAt, thrownAt, nextIndex,
  progressOf, upNextPulse, beatAt, STEP_MS, PRESS_MS, JUMP_MS, REACH_MS, SLIDE_MS, THROW_MS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/setlistMotion.js';

test('its settings: each switch true or false, a Demo a known word; none of it moves a setlist that has none', () => {
  assert.deepEqual(SETLIST_DEMOS, ['off', 'step', 'jump']);
  assert.equal(setlistMoves(setlistMotionOf({})), false);
  assert.equal(setlistMotionOf({ demo: 'shuffle' }).demo, 'off');
  for (const key of ['slide', 'changeFlash', 'nameThrown', 'changeLamp', 'upNext', 'progress', 'tempoPulse']) {
    assert.ok(setlistMoves(setlistMotionOf({ [key]: true })), key);
  }
});

test('Step: a song a press from where it stands, round to the top at the end, the pedal down a moment', () => {
  assert.deepEqual(stepDemoAt(0, 7, 2), { index: 2, pressed: false }, 'no press before the first step');
  assert.deepEqual(stepDemoAt(STEP_MS + 10, 7, 2), { index: 3, pressed: true });
  assert.equal(stepDemoAt(STEP_MS + PRESS_MS + 10, 7, 2).pressed, false);
  assert.equal(stepDemoAt(STEP_MS * 5 + 10, 7, 2).index, 0, 'round to the top');
});

test('Jump: a hand reaches for a row, then that song is picked, never the one it is on', () => {
  let prev = jumpDemoAt(0, 7, 0).index;
  for (let k = 1; k < 12; k += 1) {
    const reaching = jumpDemoAt(k * JUMP_MS - REACH_MS / 2, 7, 0);
    const picked = jumpDemoAt(k * JUMP_MS + 5, 7, 0);
    assert.equal(reaching.reach, picked.index, `${k}: the row reached for is the one picked`);
    assert.notEqual(picked.index, prev, `${k}: a different song`);
    assert.ok(picked.index >= 0 && picked.index < 7);
    prev = picked.index;
  }
  assert.equal(jumpDemoAt(10, 7, 0).reach, -1, 'no reach between');
});

test('a hand on a row takes the Demo over, and two seconds after it lets go the Demo moves it again', () => {
  assert.equal(demoPlays(10, -1, true), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS - 1, 100), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS, 100), true);
});

test('Change: the highlight slides from the old row to the new; a flash and a thrown name, each over', () => {
  assert.equal(slideY(0, 10, 100), 10);
  const mid = slideY(SLIDE_MS / 2, 10, 100);
  assert.ok(mid > 10 && mid < 100);
  assert.equal(slideY(SLIDE_MS, 10, 100), 100);
  assert.equal(slideY(-1, 10, 100), 100, 'before a change: where it is');
  assert.equal(flashAt(0), 1);
  assert.ok(thrownAt(THROW_MS * 0.8).dy < thrownAt(10).dy && thrownAt(THROW_MS * 0.8).a < 1);
  assert.equal(thrownAt(THROW_MS), null);
});

test('Ahead: the song after this one (round, if it loops); how far through; a pulse; a beat at its tempo', () => {
  assert.equal(nextIndex(2, 7), 3);
  assert.equal(nextIndex(6, 7), -1, 'the end: nothing after');
  assert.equal(nextIndex(6, 7, true), 0, 'unless it loops');
  assert.equal(nextIndex(0, 1), -1);
  assert.deepEqual([0, 3, 6].map((i) => progressOf(i, 7).toFixed(3)), ['0.143', '0.571', '1.000']);
  for (let t = 0; t < 2000; t += 50) assert.ok(upNextPulse(t) >= 0 && upNextPulse(t) <= 1);
  assert.equal(beatAt(0, 120), 1);
  assert.ok(beatAt(250, 120) < 0.1, 'fading before the next beat');
  assert.ok(Math.abs(beatAt(500, 120) - 1) < 1e-9, 'on the next beat');
  assert.equal(beatAt(100, null), 0, 'no tempo, no beat');
});
