// The Progress bar's motion as numbers (utils/progressMotion.js; docs/design/component-presets.md, The
// Progress bar): the flash, the marks, the percentage, the Demo's levels, and the Demo as a test signal.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  PROGRESS_DEMOS, progressMotionOf, progressMoves, doneFlashAt, milestonesAt, percentText, progressLevel,
  DONE_FLASH_MS, LOAD_MS, LOAD_HOLD_MS, LOAD_RESET_MS, STAGE_MS, STAGES,
} from '../src/CE_Application/utils/progressMotion.js';
import { meterTestLevel } from '../src/CE_Application/utils/meterMotion.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

test('every setting is off by default, on a Progress bar only', () => {
  assert.deepEqual(PROGRESS_DEMOS, ['off', 'load', 'stages']);
  assert.equal(progressMoves(progressMotionOf(SECTION_DEFAULTS.Progress)), false);
  assert.equal(progressMotionOf({ demo: 'spin' }).demo, 'off');
  assert.ok(createControl('ProgressBar')._children.Progress);
  assert.equal(createControl('Meter')._children.Progress, undefined, 'not on a Meter, its engine');
});

test('the flash fades; the marks light as the fill passes them; the percentage', () => {
  assert.equal(doneFlashAt(0), 1);
  assert.equal(doneFlashAt(DONE_FLASH_MS), 0);
  assert.deepEqual(milestonesAt(0.5).map((m) => m.lit), [true, true, false, false]);
  assert.deepEqual(milestonesAt(1).map((m) => m.lit), [true, true, true, true]);
  assert.deepEqual(milestonesAt(0.2).map((m) => m.lit), [false, false, false, false]);
  assert.equal(percentText(0.426), '43%');
  assert.equal(percentText(2), '100%');
});

test('Load: from empty, unevenly, never going back, to full; holds; empty again', () => {
  let last = -1;
  for (let t = 0; t < LOAD_MS; t += 37) {
    const v = progressLevel('load', t);
    assert.ok(v >= last - 1e-9 && v >= 0 && v <= 1, `${t}: ${last} -> ${v}`);
    last = v;
  }
  assert.equal(progressLevel('load', LOAD_MS + 10), 1);
  assert.equal(progressLevel('load', LOAD_MS + LOAD_HOLD_MS + 10), 0);
  assert.equal(progressLevel('load', LOAD_MS + LOAD_HOLD_MS + LOAD_RESET_MS + 1), progressLevel('load', 1), 'again');
  const early = progressLevel('load', LOAD_MS * 0.3) / 0.3;
  const stall = (progressLevel('load', LOAD_MS * 0.55) - progressLevel('load', LOAD_MS * 0.45)) / 0.1;
  assert.ok(early > 1 && stall < 0.5, 'quick at first, stalling past the middle');
});

test('Stages: a quarter at a time, held, then empty, and again', () => {
  assert.deepEqual(Array.from({ length: STAGES + 2 }, (_, k) => progressLevel('stages', k * STAGE_MS + 1)), [0, 0.25, 0.5, 0.75, 1, 0]);
  assert.equal(progressLevel('unknown', 500), 0);
});

test('the Demo is a meter test signal\'s level, the same numbers', () => {
  for (const t of [0, 900, 2500, 5300, 6200]) {
    assert.equal(meterTestLevel('load', t), progressLevel('load', t), `load ${t}`);
    assert.equal(meterTestLevel('stages', t), progressLevel('stages', t), `stages ${t}`);
  }
});
