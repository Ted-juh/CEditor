// The Numpad's motion as numbers (utils/numpadMotion.js; docs/design/component-presets.md, The Numpad): what
// its settings read as, what the Demos type (through the pad's own rules), the ring, the flight, the
// cursor, the shake, the roll and the range, and when a key takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  NUMPAD_DEMOS, numpadMotionOf, numpadMoves, demoScript, demoAt, demoPlays, flashAt, ringAt, flightAt, cursorOn, shakeAt, rollAt, rangeShare,
  KEY_MS, DOWN_MS, HOLD_MS, RING_MS, FLIGHT_MS, SHAKE_MS, ROLL_MS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/numpadMotion.js';
import { numpadConfig } from '../src/CE_Application/utils/numpadLayout.js';

const CFG = numpadConfig({ _children: { Numpad: {} } });

test('its settings: each switch true or false, a Demo a known word; none of it moves a pad that has none', () => {
  assert.deepEqual(NUMPAD_DEMOS, ['off', 'type', 'mistype']);
  assert.equal(numpadMoves(numpadMotionOf({})), false);
  assert.equal(numpadMotionOf({ demo: 'dial' }).demo, 'off');
  for (const key of ['pressFlash', 'keyRipple', 'digitFlight', 'cursor', 'commitFlash', 'valueRoll', 'rangeBar']) {
    assert.ok(numpadMoves(numpadMotionOf({ [key]: true })), key);
  }
});

test('Type: the digits typed a key at a time, then Enter commits, through the pad\'s own rules', () => {
  assert.equal(demoAt(5, 'type', 0, CFG).pending, '6');
  assert.equal(demoAt(5, 'type', 0, CFG).down, '6');
  assert.equal(demoAt(DOWN_MS + 10, 'type', 0, CFG).down, '', 'the key let go');
  assert.equal(demoAt(KEY_MS + 5, 'type', 0, CFG).pending, '64');
  const committed = demoAt(2 * KEY_MS + 5, 'type', 0, CFG);
  assert.deepEqual([committed.pending, committed.value, committed.last.committed], ['', 64, 64]);
  assert.equal(demoAt(2 * KEY_MS + HOLD_MS - 10, 'type', 0, CFG).value, 64, 'held a while');
  const { lap } = demoScript('type');
  assert.equal(demoAt(lap - 5, 'type', 0, CFG).value, 7, 'the last value of a lap');
  assert.equal(demoAt(lap + 5, 'type', 0, CFG).value, 7, 'the next lap starts from it');
});

test('Mistype: a value out of range refused and kept, cleared, and the right one typed', () => {
  const refused = demoAt(3 * KEY_MS + 5, 'mistype', 0, CFG);
  assert.deepEqual([refused.pending, refused.rejected, refused.value], ['200', 'outOfRange', 0], 'refused, not clamped');
  const cleared = demoAt(3 * KEY_MS + HOLD_MS + 5, 'mistype', 0, CFG);
  assert.equal(cleared.pending, '');
  const right = demoAt(3 * KEY_MS + HOLD_MS + 3 * KEY_MS + 5, 'mistype', 0, CFG);
  assert.equal(right.value, 42);
});

test('a key pressed takes the Demo over, and two seconds after it is let go the Demo types again', () => {
  assert.equal(demoPlays(10, -1, true), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS - 1, 100), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS, 100), true);
});

test('Keys: a flash and a ring over and gone; a digit flying up and landing', () => {
  assert.equal(flashAt(0), 1);
  assert.ok(ringAt(RING_MS * 0.8).grow > ringAt(20).grow);
  assert.equal(ringAt(RING_MS), null);
  assert.ok(flightAt(FLIGHT_MS / 2) > 0.5, 'quick off the key');
  assert.equal(flightAt(FLIGHT_MS), -1);
});

test('Display: the cursor blinking; a refusal shaken and still; the roll from the right; the range', () => {
  assert.notEqual(cursorOn(100), cursorOn(550));
  assert.equal(shakeAt(-1), 0);
  assert.ok(Array.from({ length: 10 }, (_, k) => Math.abs(shakeAt((k * SHAKE_MS) / 10))).some((v) => v > 1));
  assert.equal(shakeAt(SHAKE_MS), 0);
  const early = rollAt(ROLL_MS * 0.2, '64', '12').chars;
  assert.ok(early[1].f > early[0].f, 'the right first');
  assert.ok(rollAt(ROLL_MS * 2, '64', '12').chars.every((c) => c.f === 1));
  assert.deepEqual(rollAt(0, '7', '100').chars.map((c) => c.before), [' ', ' ', '7'], 'right-aligned');
  assert.equal(rangeShare(64, 0, 127).toFixed(3), '0.504');
  assert.equal(rangeShare(500, 0, 127), 1);
});
