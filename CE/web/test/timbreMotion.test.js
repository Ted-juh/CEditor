// The Timbre's motion as numbers (utils/timbreMotion.js; docs/design/component-presets.md, The Timbre):
// what its settings read as, where a Demo puts the puck, the path and ripples it leaves, the blend's
// colour and ring, the leading anchor, and when a hand takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  TIMBRE_DEMOS, timbreMotionOf, timbreMoves, wanderAt, visitAt, demoPlays, pushTrail, rippleDue, ringAt, blendColour,
  leaderOf, thrownAt, ringSegments, DEMO_RESUME_MS, WANDER_X_MS, WANDER_Y_MS, VISIT_MOVE_MS, VISIT_SLOT_MS, TRAIL_MS, RIPPLE_MS,
  RIPPLE_STEP, THROW_MS,
} from '../src/CE_Application/utils/timbreMotion.js';

test('its settings: each switch true or false, a Demo a known word; none of it moves a pad that has none', () => {
  assert.deepEqual(TIMBRE_DEMOS, ['off', 'wander', 'visit']);
  assert.equal(timbreMoves(timbreMotionOf({})), false);
  assert.equal(timbreMotionOf({ demo: 'drift' }).demo, 'off');
  assert.equal(timbreMotionOf({ puckTint: 'yes' }).puckTint, false);
  for (const key of ['puckTrail', 'puckRipple', 'puckTint', 'crosshair', 'weightLines', 'anchorSwell', 'nameThrown', 'targetBars', 'blendRing']) {
    assert.ok(timbreMoves(timbreMotionOf({ [key]: true })), key);
  }
  assert.ok(timbreMoves(timbreMotionOf({ demo: 'visit' })));
});

test('Wander: starts where the puck sits, never jumping it, and roams the pad without leaving it', () => {
  for (const from of [{ x: 0.3, y: 0.7 }, { x: 0.5, y: 0.5 }, { x: 0.82, y: 0.2 }]) {
    const p = wanderAt(0, from);
    assert.ok(Math.abs(p.x - from.x) < 1e-9 && Math.abs(p.y - from.y) < 1e-9, JSON.stringify(from));
  }
  const xs = [];
  for (let t = 0; t < WANDER_X_MS * 2; t += 100) {
    const p = wanderAt(t, { x: 0.5, y: 0.5 });
    assert.ok(p.x >= 0 && p.x <= 1 && p.y >= 0 && p.y <= 1);
    xs.push(p.x);
  }
  assert.ok(Math.max(...xs) - Math.min(...xs) > 0.6, 'across most of the pad');
  assert.notEqual(WANDER_X_MS, WANDER_Y_MS, 'a figure, not a line');
});

test('Visit: a hand carries the puck from where it was to each anchor in turn, and rests it there', () => {
  const anchors = [{ x: 0.15, y: 0.2 }, { x: 0.85, y: 0.85 }, { x: 0.85, y: 0.2 }, { x: 0.15, y: 0.8 }];
  const start = { x: 0.5, y: 0.5 };
  const first = visitAt(0, anchors, start);
  assert.ok(first.carrying && Math.hypot(first.x - 0.5, first.y - 0.5) < 1e-9, 'from where the puck was');
  for (let k = 0; k < 8; k += 1) {
    const rest = visitAt(k * VISIT_SLOT_MS + VISIT_MOVE_MS + 5, anchors, start);
    assert.equal(rest.carrying, false);
    assert.equal(rest.anchor, k % anchors.length, 'each in turn');
    assert.ok(Math.hypot(rest.x - anchors[rest.anchor].x, rest.y - anchors[rest.anchor].y) < 1e-9, 'on its anchor');
  }
  assert.deepEqual(visitAt(100, [], start), { x: 0.5, y: 0.5, anchor: -1, carrying: false });
});

test('a hand on the puck or an anchor takes the Demo over, and two seconds after it lets go the Demo moves it again', () => {
  assert.equal(demoPlays(500, -1), true);
  assert.equal(demoPlays(500, -1, true), false);
  assert.equal(demoPlays(900 + DEMO_RESUME_MS - 1, 900), false);
  assert.equal(demoPlays(900 + DEMO_RESUME_MS, 900), true);
});

test('Trail and Ripple: the path kept a while, one ripple each time it has gone far enough', () => {
  let trail = [];
  for (let i = 0; i < 30; i += 1) trail = pushTrail(trail, i * 80, { x: 0.1 + i * 0.02, y: 0.5 });
  assert.ok(trail.every((h) => 29 * 80 - h.t <= TRAIL_MS) && trail.length > 5);
  assert.equal(rippleDue({ x: 0.5, y: 0.5 }, { x: 0.5 + RIPPLE_STEP / 2, y: 0.5 }), false);
  assert.equal(rippleDue({ x: 0.5, y: 0.5 }, { x: 0.5 + RIPPLE_STEP, y: 0.5 }), true);
  assert.ok(ringAt(RIPPLE_MS * 0.8).r > ringAt(10).r);
  assert.equal(ringAt(RIPPLE_MS), null);
});

test('Tint: the anchors\' colours mixed by their weights; Weights and Name thrown: the leader is the heaviest', () => {
  assert.deepEqual(blendColour([[255, 0, 0], [0, 0, 255]], [0.75, 0.25]), [191, 0, 64]);
  assert.deepEqual(blendColour([], []), [255, 255, 255], 'nothing to blend: white');
  assert.equal(leaderOf([0.1, 0.6, 0.3]), 1);
  assert.equal(leaderOf([]), -1);
  assert.ok(thrownAt(THROW_MS * 0.8).dy < thrownAt(20).dy);
  assert.equal(thrownAt(THROW_MS), null);
});

test('Blend ring: the ring shared by the anchors by weight, the heaviest first, gaps between, nothing for a weightless one', () => {
  const segs = ringSegments([0.2, 0.5, 0.3, 0]);
  assert.deepEqual(segs.map((s) => s.i), [1, 2, 0]);
  const spans = segs.map((s) => s.to - s.from + 4);
  assert.ok(Math.abs(spans[0] - 180) < 1e-9 && Math.abs(spans[1] - 108) < 1e-9 && Math.abs(spans[2] - 72) < 1e-9);
  assert.ok(segs.every((s, k) => k === 0 || s.from > segs[k - 1].to), 'in order round, apart');
  assert.deepEqual(ringSegments([1]), [{ i: 0, from: 0, to: 360 }], 'one anchor: the whole ring');
  assert.deepEqual(ringSegments([0, 0]), []);
});
