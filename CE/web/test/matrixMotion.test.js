// matrixMotion.test.js — the Matrix's motion as numbers (utils/matrixMotion.js): the Demo's amounts (a
// sweep, and routes patched in by a hand drawn as one) and how a hand takes it over; each route's pulse,
// carried on as its depth changes; the glow, the sources' lamps and the sums; a jump, a flash and a value
// thrown. What it draws is held in a browser by browser-checks/matrixShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  MATRIX_DEMOS, MATRIX_MOTION_SWITCHES, DEMO_RESUME_MS, FLASH_MS, THROW_MS, JUMP, PATCH_DRAG_MS, PATCH_HOLD_MS, PATCH_SLOT_MS,
  matrixMotionOf, matrixMoves, demoAmountsAt, patchOrder, patchHandAt, demoPlays, pulsePeriod, advancePulses, routePoint,
  glowOf, sourcePulseAt, destinationSums, jumpsBetween, flashAt, thrownAt, amountText,
} from '../src/CE_Application/utils/matrixMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const BASE = [0.6, 0, 0, 0, 0, -0.45, 0, 0, 0, 0, 0.8, 0, 0, 0, 0, 0.3];

test('every setting is off by default, and a matrix with none of it on draws as it always has', () => {
  assert.equal(matrixMoves(matrixMotionOf({})), false);
  assert.equal(matrixMotionOf({ demo: 'wobble' }).demo, 'off');
  assert.equal(matrixMoves(matrixMotionOf({ demo: 'sweep' })), true);
  assert.equal(matrixMoves(matrixMotionOf({ cellGlow: 'yes' })), false, 'a switch is true or it is off');
  const fresh = createControl('Matrix')._children.Matrix;
  assert.equal(matrixMoves(matrixMotionOf(fresh)), false);
  for (const key of [...MATRIX_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(MATRIX_DEMOS, ['off', 'sweep', 'patch']);
});

test('the Sweep breathes each route already patched, never past its depth nor across zero; the rest stay at nothing', () => {
  for (let t = 0; t < 20000; t += 137) {
    const a = demoAmountsAt('sweep', t, BASE, 4, 4);
    assert.equal(a.length, 16);
    a.forEach((v, i) => {
      if (BASE[i] === 0) assert.equal(v, 0);
      else {
        assert.equal(Math.sign(v), Math.sign(BASE[i]), `cell ${i} keeps its sign`);
        assert.ok(Math.abs(v) <= Math.abs(BASE[i]) + 1e-9 && Math.abs(v) >= Math.abs(BASE[i]) * 0.25 - 1e-9, `cell ${i}: ${v}`);
      }
    });
  }
  const spread = [0, 1, 2, 3].map((k) => demoAmountsAt('sweep', 2000 + k * 900, BASE, 4, 4)[0]);
  assert.ok(Math.max(...spread) - Math.min(...spread) > 0.1, 'and it moves');
  assert.equal(demoAmountsAt('off', 100, BASE, 4, 4), null);
});

test('the Patch demo\'s hand walks the diagonals, drags each route in, lets go, holds it and pulls it out', () => {
  assert.deepEqual(patchOrder(3, 3), [0, 1, 3, 2, 4, 6, 5, 7, 8]);
  assert.equal(patchOrder(4, 4).length, 16);
  const start = patchHandAt(0, 4, 4);
  assert.deepEqual([start.idx, start.holding, start.amount], [0, true, 0]);
  const mid = patchHandAt(PATCH_DRAG_MS / 2, 4, 4);
  assert.ok(mid.holding && mid.amount > 0 && mid.amount < 0.75, 'dragged in');
  const letGo = patchHandAt(PATCH_DRAG_MS + 10, 4, 4);
  assert.deepEqual([letGo.holding, letGo.amount, letGo.sinceLetGo], [false, 0.75, 10]);
  assert.equal(patchHandAt(PATCH_DRAG_MS + PATCH_HOLD_MS + 10, 4, 4).amount, 0, 'pulled out');
  const next = patchHandAt(PATCH_SLOT_MS + PATCH_DRAG_MS + 1, 4, 4);
  assert.deepEqual([next.idx, next.target], [1, -0.75], 'the next route, upside down by turns');
  assert.equal(patchHandAt(PATCH_SLOT_MS + PATCH_DRAG_MS + 1, 4, 4, { bipolar: false }).target, 0.75, 'never below 0 unipolar');
  const amounts = demoAmountsAt('patch', PATCH_DRAG_MS + 100, BASE, 4, 4);
  assert.deepEqual(amounts.map((v, i) => (v ? i : -1)).filter((i) => i >= 0), [0], 'one route at a time');
});

test('a hand takes the Demo over, and it moves again a while after the hand lets go', () => {
  assert.equal(demoPlays(5000, -1), true);
  assert.equal(demoPlays(5000, -1, true), false, 'held');
  assert.equal(demoPlays(5000, 4000), false, 'just let go');
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('a route\'s pulse runs as fast as it is deep, carries on as the depth changes, and starts where it is its own', () => {
  assert.equal(pulsePeriod(1), 900);
  assert.equal(pulsePeriod(-1), 900, 'upside down as fast');
  assert.ok(pulsePeriod(0.1) > 2500);
  const first = advancePulses([], 0, BASE);
  assert.equal(first[1], null, 'none on an unpatched route');
  assert.ok(Math.abs(first[0] - 0) < 1e-9 && Math.abs(first[5] - (5 * 0.379) % 1) < 1e-9);
  let phases = first;
  let amounts = BASE;
  for (let k = 0; k < 120; k += 1) {
    const before = phases[0];
    amounts = amounts.map((a, i) => (i === 0 ? 0.2 + 0.7 * (k % 7) / 6 : a));
    phases = advancePulses(phases, 16, amounts);
    const step = (phases[0] - before + 1) % 1;
    assert.ok(step > 0 && step < 0.02, `step ${step}: never a jump, whatever the depth does`);
  }
  assert.deepEqual(routePoint(0, { x0: 50, rowY: 80, cellX: 150, cellY: 80, y0: 20 }), { x: 50, y: 80 });
  assert.deepEqual(routePoint(0.5, { x0: 50, rowY: 80, cellX: 150, cellY: 80, y0: 20 }), { x: 130, y: 80 }, 'along the row first');
  assert.deepEqual(routePoint(1, { x0: 50, rowY: 80, cellX: 150, cellY: 80, y0: 20 }), { x: 150, y: 20 }, 'then up to its destination');
});

test('the glow, the sources\' lamps and the sums', () => {
  assert.equal(glowOf(-0.45), 0.45);
  assert.equal(glowOf(3), 1);
  const lamps = [0, 1, 2].map((row) => [0, 400, 800, 1200].map((t) => sourcePulseAt(t, row).toFixed(3)).join());
  assert.equal(new Set(lamps).size, 3, 'each source at a rate of its own');
  assert.deepEqual(destinationSums([0.5, 0, 0.3, -0.4, 0.8, 0.6], 3, 2).map((v) => Math.round(v * 100) / 100), [1, 0.2], 'within ±1');
  assert.deepEqual(destinationSums([-0.5, -0.6], 2, 1, false), [0], 'never below 0 unipolar');
});

test('a jump flashes and fades; a value thrown rises and fades; amounts said as signs and two places', () => {
  assert.deepEqual(jumpsBetween([0, 0.5, 0], [0.1, 0, JUMP + 0.01]), [1, 2]);
  assert.equal(flashAt(0), 1);
  assert.ok(flashAt(FLASH_MS / 2) < 0.5 && flashAt(FLASH_MS / 2) > 0);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.equal(flashAt(-1), 0);
  const early = thrownAt(10);
  const late = thrownAt(THROW_MS * 0.8);
  assert.ok(early.a === 1 && late.dy < early.dy && late.a < 1);
  assert.equal(thrownAt(THROW_MS), null);
  assert.deepEqual([0.6, -0.45, 0, 1.4, 0.004].map(amountText), ['+0.60', '−0.45', '0.00', '+1.00', '0.00']);
});
