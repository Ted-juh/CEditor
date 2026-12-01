// The Number's and the Range's motion as numbers (utils/spinnerMotion.js; docs/design/component-presets.md,
// The Number and the Range): the flashes, the thrown and old numbers, the bar, the Demo's values, the takeover.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  SPINNER_DEMOS, spinnerMotionOf, spinnerMoves, flashAt, thrownAt, oldValueAt, deltaText, fractionOf,
  demoValue, demoRange, demoPlays, STEP_FLASH_MS, THROW_MS, DEMO_STEP_MS, COUNT_STEPS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/spinnerMotion.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

test('every setting is off by default, on a Number and a Range alike, and nothing else has the section', () => {
  assert.deepEqual(SPINNER_DEMOS, ['off', 'count', 'wander']);
  assert.equal(spinnerMoves(spinnerMotionOf(SECTION_DEFAULTS.Spinner)), false);
  assert.equal(spinnerMotionOf({ demo: 'spin' }).demo, 'off');
  for (const type of ['Number', 'Range']) assert.ok(createControl(type)._children.Spinner, type);
  for (const type of ['Knob', 'Slider']) assert.equal(createControl(type)._children.Spinner, undefined, type);
});

test('flashes fade; the change thrown up and the old number away the way it went, both gone after', () => {
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(STEP_FLASH_MS), 0);
  assert.ok(thrownAt(THROW_MS / 2).dy < 0);
  assert.equal(thrownAt(THROW_MS), null);
  assert.ok(oldValueAt(THROW_MS / 2, 1).dy < 0, 'up as it rises');
  assert.ok(oldValueAt(THROW_MS / 2, -1).dy > 0, 'down as it falls');
  assert.equal(oldValueAt(THROW_MS, 1), null);
});

test('the change in words: a sign, a true minus, the step\'s decimals', () => {
  assert.equal(deltaText(1), '+1');
  assert.equal(deltaText(-3), '−3');
  assert.equal(deltaText(0.5, 0.1), '+0.5');
  assert.equal(deltaText(-0.25, 0.05), '−0.25');
  assert.equal(fractionOf(120, 40, 240), 0.4);
  assert.equal(fractionOf(500, 0, 100), 1);
  assert.equal(fractionOf(5, 5, 5), 0);
});

test('Count: up a step at a time from where it is, back down, round again; down first with no room above', () => {
  const lim = { min: 40, max: 240, step: 1 };
  const at = (k) => demoValue(k * DEMO_STEP_MS + 1, 120, lim, 'count');
  assert.deepEqual([0, 1, 2, COUNT_STEPS, COUNT_STEPS + 1, 2 * COUNT_STEPS].map(at), [120, 121, 122, 120 + COUNT_STEPS, 120 + COUNT_STEPS - 1, 120]);
  assert.equal(demoValue(DEMO_STEP_MS + 1, 240, lim, 'count'), 239, 'no room above: down');
  assert.equal(demoValue(DEMO_STEP_MS + 1, 1.0, { min: 0, max: 2, step: 0.5 }, 'count'), 0.5, 'no room for six steps above: down, on its step');
  assert.equal(demoValue(DEMO_STEP_MS + 1, 1.0, { min: 0, max: 10, step: 0.5 }, 'count'), 1.5, 'room: up, on its step');
});

test('Wander: a step of one to three either way each time, never past an end', () => {
  const lim = { min: -3, max: 3, step: 1 };
  let last = 0;
  for (let k = 1; k < 200; k += 1) {
    const v = demoValue(k * DEMO_STEP_MS + 1, 0, lim, 'wander');
    assert.ok(v >= -3 && v <= 3 && Math.abs(v - last) <= 3, `${k}: ${last} -> ${v}`);
    last = v;
  }
});

test('a Range\'s Demo: Count spreads the ends and closes them, Wander moves each; low never past high', () => {
  const lim = { min: 0, max: 127, step: 1 };
  const spread = demoRange(3 * DEMO_STEP_MS + 1, 36, 84, lim, 'count');
  assert.deepEqual(spread, { start: 33, end: 87 });
  assert.deepEqual(demoRange(2 * COUNT_STEPS * DEMO_STEP_MS + 1, 36, 84, lim, 'count'), { start: 36, end: 84 }, 'closed again');
  for (let t = 0; t < 40000; t += 137) {
    const r = demoRange(t, 60, 64, lim, 'wander');
    assert.ok(r.start <= r.end && r.start >= 0 && r.end <= 127, `${t}: ${JSON.stringify(r)}`);
  }
});

test('a hand on the spinner holds the Demo; two seconds after it lets go, it carries on', () => {
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000, -1, true), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});
