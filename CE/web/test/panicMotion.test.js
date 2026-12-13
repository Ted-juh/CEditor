// The Panic's motion as numbers (utils/panicMotion.js; docs/design/component-presets.md, The Panic): what
// its settings read as, when the Drill presses, the hazard, the beacon and the scope, the shockwave, the
// sweep across the channels and the sent tick, and when a real press takes the Drill over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  PANIC_DEMOS, panicMotionOf, panicMoves, drillAt, demoPlays, hazardOffset, beaconAt, scopeOf, shockAt, sweepAt, flashAt, sentAt,
  DRILL_MS, REACH_MS, SHOCK_MS, SWEEP_MS, SENT_MS, BEACON_MS, HAZARD_MS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/panicMotion.js';

test('its settings: each switch true or false, a Demo a known word; none of it moves a button that has none', () => {
  assert.deepEqual(PANIC_DEMOS, ['off', 'drill']);
  assert.equal(panicMoves(panicMotionOf({})), false);
  assert.equal(panicMotionOf({ demo: 'storm' }).demo, 'off');
  for (const key of ['hazard', 'beacon', 'scopeTicks', 'shockwave', 'channelSweep', 'sentTick']) assert.ok(panicMoves(panicMotionOf({ [key]: true })), key);
});

test('Drill: the hand comes down on the button, presses it, and does it again a while later', () => {
  assert.deepEqual(drillAt(100), { lastPress: -1, hand: 0, pressing: false }, 'nothing before the first');
  const coming = drillAt(DRILL_MS - REACH_MS - REACH_MS / 2);
  assert.ok(coming.hand > 0 && coming.hand < 1 && coming.lastPress === -1, 'reaching');
  const pressed = drillAt(DRILL_MS - REACH_MS + 50);
  assert.deepEqual([pressed.lastPress, pressed.pressing, pressed.hand], [DRILL_MS - REACH_MS, true, 1]);
  assert.equal(drillAt(DRILL_MS - REACH_MS + 400).pressing, false, 'let go');
  assert.equal(drillAt(2 * DRILL_MS - REACH_MS + 10).lastPress, 2 * DRILL_MS - REACH_MS, 'again');
});

test('a real press takes the Drill over, and two seconds after it the Drill resumes', () => {
  assert.equal(demoPlays(10, -1, true), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS - 1, 100), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS, 100), true);
});

test('Alarm: the stripes running round, the beacon swelling and falling, the channels it reaches', () => {
  assert.equal(hazardOffset(0), 0);
  assert.equal(hazardOffset(HAZARD_MS / 2), 0.5);
  assert.equal(hazardOffset(HAZARD_MS), 0, 'round again');
  assert.equal(beaconAt(0), 0);
  assert.ok(Math.abs(beaconAt(BEACON_MS / 2) - 1) < 1e-9);
  assert.equal(scopeOf('all', 3).filter(Boolean).length, 16);
  assert.deepEqual(scopeOf('channel', 10).map((on, i) => on && i + 1).filter(Boolean), [10]);
});

test('Fire: a shockwave spreading and gone; the channels lit in turn; the tick held, then fading', () => {
  assert.ok(shockAt(SHOCK_MS * 0.7).grow > shockAt(20).grow);
  assert.equal(shockAt(SHOCK_MS), null);
  assert.equal(sweepAt(0), 0);
  assert.equal(sweepAt(SWEEP_MS / 2), 8);
  assert.equal(sweepAt(SWEEP_MS + 100), 16, 'all lit a moment');
  assert.equal(sweepAt(SWEEP_MS + 240), -1, 'then done');
  assert.equal(flashAt(0), 1);
  assert.equal(sentAt(SENT_MS * 0.5), 1);
  assert.ok(sentAt(SENT_MS * 0.8) < 1 && sentAt(SENT_MS * 0.8) > 0);
  assert.equal(sentAt(SENT_MS), 0);
});
