// The Constraint's motion as numbers (utils/constraintMotion.js; docs/design/component-presets.md, The
// Constraint): what its settings read as, what the Demos' hands do to the bars (the rule kept), which bars
// were pushed, the stack, the ghosts and the deltas, and when a hand takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  CONSTRAINT_DEMOS, constraintMotionOf, constraintMoves, dragDemoAt, cycleDemoAt, demoPlays, pushedBy, stackOf, flashAt, chainAt,
  ghostAt, deltaText, deltaAt, DRAG_MS, SLOT_MS, REACH_MS, MOVE_MS, DEMO_RESUME_MS, GHOST_MS, DELTA_MS, CHAIN_MS,
} from '../src/CE_Application/utils/constraintMotion.js';
import { constraintSatisfied } from '../src/CE_Application/utils/constraintLayout.js';

const START = [0.5, 0.3, 0.2];

test('its settings: each switch true or false, a Demo a known word; none of it moves a cell that has none', () => {
  assert.deepEqual(CONSTRAINT_DEMOS, ['off', 'drag', 'cycle']);
  assert.equal(constraintMoves(constraintMotionOf({})), false);
  assert.equal(constraintMotionOf({ demo: 'shake' }).demo, 'off');
  for (const key of ['pushArrows', 'sumStack', 'chainPulse', 'badgeFlash', 'ghosts', 'driverGlow', 'deltas']) {
    assert.ok(constraintMoves(constraintMotionOf({ [key]: true })), key);
  }
});

test('Drag: the first bar swung from where it is, the rule kept every moment', () => {
  assert.deepEqual(dragDemoAt(0, START, 'sum').values.map((v) => v.toFixed(6)), START.map((v) => v.toFixed(6)), 'no jump');
  for (let t = 0; t < DRAG_MS; t += 150) {
    const d = dragDemoAt(t, START, 'sum');
    assert.equal(d.index, 0);
    assert.ok(constraintSatisfied(d.values, 'sum'), `${t}: sums to one`);
  }
  assert.ok(dragDemoAt(DRAG_MS / 4, START, 'sum').values[0] > 0.8, 'up');
  assert.ok(dragDemoAt((3 * DRAG_MS) / 4, START, 'sum').values[0] < 0.2, 'and down');
});

test('Cycle: each bar taken in turn, reached for, dragged, let go; the next from where the last left them', () => {
  for (const mode of ['sum', 'order', 'mirror']) {
    const seen = [];
    for (let k = 0; k < 6; k += 1) {
      const reaching = cycleDemoAt(k * SLOT_MS + 10, START, mode);
      const moving = cycleDemoAt(k * SLOT_MS + REACH_MS + MOVE_MS / 2, START, mode);
      assert.equal(reaching.holding, false, `${mode} ${k}: reaching`);
      assert.equal(moving.holding, true, `${mode} ${k}: dragging`);
      assert.equal(moving.index, k % 3);
      assert.ok(constraintSatisfied(moving.values, mode), `${mode} ${k}: the rule kept`);
      seen.push(moving.index);
    }
    assert.deepEqual(seen, [0, 1, 2, 0, 1, 2]);
  }
  const endOfFirst = cycleDemoAt(SLOT_MS - 1, START, 'sum').values;
  const startOfSecond = cycleDemoAt(SLOT_MS + 1, START, 'sum').values;
  assert.deepEqual(startOfSecond.map((v) => v.toFixed(6)), endOfFirst.map((v) => v.toFixed(6)), 'from where the last left them');
});

test('a hand on a bar takes the Demo over, and two seconds after it lets go the Demo moves them again', () => {
  assert.equal(demoPlays(10, -1, true), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS - 1, 100), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS, 100), true);
});

test('Rule: the bars pushed, the way they went, the driven one left out; a sum stacked to its total', () => {
  assert.deepEqual(pushedBy([0.5, 0.3, 0.2], [0.6, 0.24, 0.16], 0), [{ i: 1, dir: -1 }, { i: 2, dir: -1 }]);
  assert.deepEqual(pushedBy([0.5, 0.3, 0.2], [0.4, 0.36, 0.24], 0), [{ i: 1, dir: 1 }, { i: 2, dir: 1 }]);
  assert.deepEqual(pushedBy([0.5, 0.3], [0.5, 0.3], 0), [], 'nothing moved');
  const stack = stackOf([0.5, 0.3, 0.2]);
  assert.deepEqual(stack.map((b) => [b.from, b.to].map((v) => v.toFixed(2))), [['0.00', '0.50'], ['0.50', '0.80'], ['0.80', '1.00']]);
  assert.deepEqual(stackOf([0, 0]), []);
  assert.equal(flashAt(0), 1);
  assert.ok(chainAt(CHAIN_MS / 2) > 0 && chainAt(CHAIN_MS / 2) < 1);
  assert.equal(chainAt(CHAIN_MS), -1);
});

test('Bars: a ghost fading, a delta written in hundredths and thrown up', () => {
  assert.equal(ghostAt(0), 1);
  assert.equal(ghostAt(GHOST_MS), 0);
  assert.deepEqual([0.12, -0.05, 0.001, 0].map(deltaText), ['+12', '−5', '', '']);
  assert.ok(deltaAt(DELTA_MS * 0.8).dy < deltaAt(10).dy);
  assert.equal(deltaAt(DELTA_MS), null);
});
