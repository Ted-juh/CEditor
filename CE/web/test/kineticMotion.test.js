// kineticMotion.test.js — the Kinetic's motion as numbers (utils/kineticMotion.js): the Demo's balls (one
// flung by a hand drawn as one, one falling as the box tips) and how a hand takes them over; the wall hit,
// the squash, the flash, the ring, the heat, the ghosts. What it draws is held in a browser by
// browser-checks/kineticShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  KINETIC_DEMOS, KINETIC_MOTION_SWITCHES, DEMO_RESUME_MS, FLING_REACH_MS, FLING_CARRY_MS, FLING_SLOT_MS, TILT_MS, TILT_MAX, TILT_GRAVITY,
  FLASH_MS, RING_MS, GHOSTS,
  kineticMotionOf, kineticMoves, flingHandAt, carriedTo, tiltAt, demoStep, demoPlays, wallOf, squashOf, flashAt, ringAt, heatOf, pushGhost,
} from '../src/CE_Application/utils/kineticMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { kineticParams } from '../src/CE_Application/utils/kineticLayout.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

test('every setting is off by default, and a kinetic with none of it on draws as it always has', () => {
  assert.equal(kineticMoves(kineticMotionOf({})), false);
  assert.equal(kineticMotionOf({ demo: 'throw' }).demo, 'off');
  assert.equal(kineticMoves(kineticMotionOf({ demo: 'tilt' })), true);
  assert.equal(kineticMoves(kineticMotionOf({ ghosts: 1 })), false, 'a switch is true or it is off');
  const fresh = createControl('Kinetic')._children.Kinetic;
  assert.equal(kineticMoves(kineticMotionOf(fresh)), false);
  for (const key of [...KINETIC_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(KINETIC_DEMOS, ['off', 'fling', 'tilt']);
});

test('the Fling demo\'s hand reaches, carries the ball along its throw, throws it, and lets it fly', () => {
  assert.equal(flingHandAt(0).phase, 'reach');
  const carry = flingHandAt(FLING_REACH_MS + FLING_CARRY_MS / 2);
  assert.equal(carry.phase, 'carry');
  assert.ok(carry.carry > 0.4 && carry.carry < 0.6);
  const fly = flingHandAt(FLING_REACH_MS + FLING_CARRY_MS + 10);
  assert.deepEqual([fly.phase, fly.sinceThrow], ['fly', 10]);
  assert.notDeepEqual(flingHandAt(FLING_SLOT_MS + 10).throwV, flingHandAt(10).throwV, 'a new throw each time');
  const sp = Math.hypot(fly.throwV.vx, fly.throwV.vy);
  assert.ok(sp >= 0.8 && sp <= 1.5);
  const from = { x: 0.5, y: 0.5 };
  const at = carriedTo(from, { vx: 1, vy: 0 }, 1);
  assert.ok(at.x > 0.6 && near(at.y, 0.5), 'carried along the throw');
  assert.deepEqual(carriedTo(from, { vx: 1, vy: 0 }, 0), from);
});

test('the Tilt demo tips the box one way and the other, its pull always as strong', () => {
  const g0 = tiltAt(0);
  assert.ok(near(g0.angle, 0) && near(g0.gx, 0) && near(g0.gy, TILT_GRAVITY));
  const g1 = tiltAt(TILT_MS / 4);
  assert.ok(near(g1.angle, TILT_MAX) && g1.gx > 0);
  assert.ok(tiltAt((3 * TILT_MS) / 4).gx < 0, 'and the other way');
  assert.ok(near(Math.hypot(g1.gx, g1.gy), TILT_GRAVITY));
  const p = kineticParams(createControl('Kinetic'));
  let ball = { x: 0.5, y: 0.5, vx: 0, vy: 0 };
  for (let k = 0; k < 30; k += 1) ball = demoStep(ball, 0.016, { ...p, gravity: 0 }, 2);
  assert.ok(ball.x > 0.5 && ball.vx > 0, 'pulled sideways');
});

test('a hand flinging the real ball takes the Demo over, and it moves again a while after', () => {
  assert.equal(demoPlays(5000, -1), true);
  assert.equal(demoPlays(5000, -1, true), false);
  assert.equal(demoPlays(5000, 4000), false);
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('the wall hit, the squash against it and the stretch in flight; the flash; the ring', () => {
  assert.equal(wallOf({ x: 0.01, y: 0.5 }), 'left');
  assert.equal(wallOf({ x: 0.5, y: 0.99 }), 'top', 'y is up');
  assert.equal(wallOf({ x: 0.5, y: 0.5 }), '');
  const flying = squashOf({ vx: 1, vy: 0 }, 1);
  assert.ok(flying.sx > 1.3 && flying.sy < 1 && near(flying.angle, 0), 'stretched along its flight');
  const hit = squashOf({ vx: 1, vy: 0 }, 1, 'left', 0);
  assert.ok(hit.sx < 1 && hit.sy > 1 && hit.angle === 0, 'flattened against the wall');
  assert.equal(squashOf({ vx: 0, vy: 1 }, 1, 'top', 0).angle, 90);
  assert.ok(squashOf({ vx: 1, vy: 0 }, 1, 'left', 200).sx > 1.3, 'and stretched again after');
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(FLASH_MS), 0);
  const r = ringAt(10);
  assert.ok(ringAt(RING_MS * 0.8).r > r.r && ringAt(RING_MS) === null);
});

test('hotter the faster; ghosts kept a few at a time, one every while', () => {
  assert.ok(heatOf(1).glow > heatOf(0.2).glow && heatOf(1).white === 1 && heatOf(0).white === 0);
  let g = [];
  for (let t = 0; t <= 1000; t += 16) g = pushGhost(g, t, { x: t / 1000, y: 0.5 });
  assert.equal(g.length, GHOSTS);
  assert.ok(g.every((p, i) => i === 0 || p.t - g[i - 1].t >= 90));
});
