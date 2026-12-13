// The touch strip's own motion as numbers (utils/wheelMotion.js, the strip's part; docs/design/
// component-presets.md, The Touch strip): the Tap demo's places and its finger, the rings where a finger
// lands, the trail as it slides.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  WHEEL_DEMOS, STRIP_ONLY, TAP_PLACES, TAP_MS, TAP_DOWN_MS, TOUCH_RING_MS, TRAIL_MS, wheelMotionOf, wheelMoves, demoValue, demoShown,
  tapTouching, touchRingAt, pushTrail,
} from '../src/CE_Application/utils/wheelMotion.js';

test('the strip\'s settings read as switches, and its Tap demo is a word the Ribbon knows', () => {
  assert.ok(WHEEL_DEMOS.includes('tap'));
  assert.deepEqual(STRIP_ONLY, ['touchRings', 'fingerTrail', 'touchGlow']);
  for (const key of STRIP_ONLY) {
    assert.equal(wheelMotionOf({ [key]: true })[key], true, key);
    assert.ok(wheelMoves(wheelMotionOf({ [key]: true })), key);
    assert.equal(wheelMotionOf({ [key]: 'yes' })[key], false, `${key}: only true`);
  }
});

test('Tap: a finger landing at one place after another, down a while at each, round again', () => {
  for (let k = 0; k < TAP_PLACES.length * 2; k += 1) {
    assert.equal(demoValue('tap', k * TAP_MS + 10), TAP_PLACES[k % TAP_PLACES.length], `${k}`);
    assert.equal(tapTouching(k * TAP_MS + 10), true, `${k}: down`);
    assert.equal(tapTouching(k * TAP_MS + TAP_DOWN_MS + 10), false, `${k}: lifted`);
  }
  assert.ok(new Set(TAP_PLACES).size === TAP_PLACES.length, 'never the same place twice in a lap');
  assert.equal(demoShown('tap', 100, 0, { held: true }), null, 'a real finger takes it over');
});

test('Touch rings: spreading from where it landed, fading, gone', () => {
  assert.equal(touchRingAt(0).r, 0);
  assert.ok(touchRingAt(TOUCH_RING_MS * 0.7).r > touchRingAt(TOUCH_RING_MS * 0.2).r);
  assert.ok(touchRingAt(TOUCH_RING_MS * 0.7).a < touchRingAt(TOUCH_RING_MS * 0.2).a);
  assert.equal(touchRingAt(TOUCH_RING_MS), null);
  assert.equal(touchRingAt(-1), null);
});

test('Trail: where the finger slid, kept a while; a finger standing still adds nothing', () => {
  let trail = [];
  for (let t = 0; t < 1500; t += 50) trail = pushTrail(trail, t, t / 1500);
  assert.ok(trail.every((h) => 1450 - h.t <= TRAIL_MS) && trail.length > 5);
  const still = pushTrail(trail, 1500, trail.at(-1).v);
  assert.equal(still.length, trail.filter((h) => 1500 - h.t <= TRAIL_MS).length);
});
