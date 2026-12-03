// joystickMotion.test.js — the XY pad's motion as numbers (utils/joystickMotion.js): the demo's paths
// and how a hand takes it over, the trail by time, the puck's stretch and settle, the field, the
// corners and the readouts. What it draws is held in a browser by browser-checks/joystickShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  JOYSTICK_DEMOS, JOYSTICK_TRAIL_STYLES, TRAIL_MS, DEMO_RESUME_MS, DEMO_BLEND_MS, SETTLE_MS, RIPPLE_MS, THROW_MS, DRAW_ON_MS,
  joystickMotionOf, joystickMoves, demoPosition, demoShown, trailAlpha, trailWith, trailShown, echoesOf, spacedBy,
  velocityOf, stretchOf, settleScale, rippleAt, glowPulse, gridGlow, quadrantOf, drawOnAt, popScale, cornerWeights,
  blendText, axisText, valuesText, thrownAt, axisNames,
} from '../src/CE_Application/utils/joystickMotion.js';
import { joystickPortValues } from '../src/CE_Application/utils/joystickLayout.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { midiControlBindingFrom } from '../src/CE_Application/utils/midiControlBindings.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

test('every setting is off by default, and a pad with none of it on does not move', () => {
  const motion = joystickMotionOf({});
  assert.equal(joystickMoves(motion), false);
  assert.equal(motion.trailStyle, 'line');
  assert.equal(motion.demo, 'off');
  assert.equal(joystickMotionOf({ trailStyle: 'glitter', demo: 'spiral' }).trailStyle, 'line', 'an unknown word is the default');
  assert.equal(joystickMoves(joystickMotionOf({ trailStyle: 'comet' })), true);
  assert.equal(joystickMoves(joystickMotionOf({ demo: 'circle' })), true);
  assert.equal(joystickMoves(joystickMotionOf({ rulers: true })), true);
  // And the defaults are what a new pad carries: the section knows every one.
  const fresh = createControl('VectorJoystick')._children.Joystick;
  assert.equal(joystickMoves(joystickMotionOf(fresh)), false);
  for (const key of Object.keys(motion)) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(JOYSTICK_TRAIL_STYLES, ['line', 'comet', 'ribbon', 'dots', 'echo', 'ink']);
  assert.deepEqual(JOYSTICK_DEMOS, ['off', 'circle', 'figure8', 'scribble']);
});

test('the demo\'s paths stay on the pad, and the circle and the eight come round', () => {
  for (const kind of ['circle', 'figure8', 'scribble']) {
    for (let t = 0; t < 30000; t += 37) {
      const p = demoPosition(kind, t);
      assert.ok(p.x >= 0.1 && p.x <= 0.9 && p.y >= 0.1 && p.y <= 0.9, `${kind} at ${t}: ${p.x}, ${p.y}`);
    }
  }
  for (const kind of ['circle', 'figure8']) {
    const a = demoPosition(kind, 1000);
    const b = demoPosition(kind, 1000 + 4200);
    assert.ok(near(a.x, b.x, 1e-9) && near(a.y, b.y, 1e-9), kind);
  }
  assert.equal(demoPosition('off', 100), null);
});

test('a hand takes the demo over; let go, it waits, then eases back in from where the hand left it', () => {
  const from = { x: 0.2, y: 0.8 };
  assert.equal(demoShown('circle', 5000, 0, { held: true }), null, 'held: the hand\'s');
  assert.deepEqual(demoShown('circle', 5000, 0), demoPosition('circle', 5000), 'never touched: the path');
  assert.equal(demoShown('circle', 5000, 0, { releasedAt: 4000, from }), null, 'let go a second ago: still the hand\'s');
  const start = demoShown('circle', 4000 + DEMO_RESUME_MS, 0, { releasedAt: 4000, from });
  assert.ok(near(start.x, from.x, 1e-6) && near(start.y, from.y, 1e-6), 'it starts where the hand left it');
  const mid = demoShown('circle', 4000 + DEMO_RESUME_MS + DEMO_BLEND_MS / 2, 0, { releasedAt: 4000, from });
  const path = demoPosition('circle', 4000 + DEMO_RESUME_MS + DEMO_BLEND_MS / 2);
  assert.ok(Math.hypot(mid.x - from.x, mid.y - from.y) > 0.01 && Math.hypot(mid.x - path.x, mid.y - path.y) > 0.001, 'half way, between the two');
  const t = 4000 + DEMO_RESUME_MS + DEMO_BLEND_MS + 10;
  assert.deepEqual(demoShown('circle', t, 0, { releasedAt: 4000, from }), demoPosition('circle', t), 'then the path again');
  assert.equal(demoShown('off', 100, 0), null);
});

test('a trail is kept by time, not by count, and fades as it ages', () => {
  assert.equal(trailAlpha('comet', 0), 1);
  assert.ok(near(trailAlpha('comet', TRAIL_MS.comet / 2), 0.5));
  assert.equal(trailAlpha('comet', TRAIL_MS.comet * 2), 0);
  assert.ok(trailAlpha('ink', TRAIL_MS.ink / 2) > 0.7, 'ink holds on, then goes');
  assert.equal(trailAlpha('line', 99999), 1, 'the old line does not fade');
  let points = [];
  for (let t = 0; t <= 2000; t += 20) points = trailWith(points, { x: t / 2000, y: 0.5, t }, 'comet');
  assert.ok(points.every((p) => 2000 - p.t <= TRAIL_MS.comet), 'older than a comet keeps: dropped');
  assert.equal(trailWith(points, { ...points.at(-1) }, 'comet').length, points.length, 'standing still adds nothing');
  const shown = trailShown(points, 'comet', 2000);
  assert.ok(shown.length > 10 && shown.at(-1).a > shown[0].a, 'the newest is the strongest');
  let long = [];
  for (let t = 0; t < 5000; t += 5) long = trailWith(long, { x: (t % 997) / 997, y: 0.5, t }, 'ink');
  assert.ok(long.length <= 240, `${long.length} points kept`);
});

test('echoes are spaced out by time, dots by distance', () => {
  const points = Array.from({ length: 50 }, (_, i) => ({ x: i / 50, y: 0.5, t: i * 10 }));
  const echoes = echoesOf(points, 500, 70);
  for (let i = 1; i < echoes.length; i += 1) assert.ok(echoes[i].t - echoes[i - 1].t >= 70);
  const px = Array.from({ length: 40 }, (_, i) => ({ px: i * 2, py: 0 }));
  const dots = spacedBy(px, 9);
  for (let i = 1; i < dots.length; i += 1) assert.ok(dots[i].px - dots[i - 1].px >= 9);
  assert.equal(dots.at(-1).px, 78, 'the newest is always kept');
});

test('the puck stretches along a fast move, never past 1.45, keeping its area; and settles back to round', () => {
  assert.deepEqual(stretchOf(0, 0), { along: 1, across: 1, angle: 0 });
  const fast = stretchOf(10, 0);
  assert.ok(near(fast.along, 1.45) && near(fast.along * fast.across * fast.across, 1, 1e-9));
  assert.ok(near(stretchOf(0, 2).angle, -90), 'up the pad is up the screen');
  const v = velocityOf([{ x: 0, y: 0, t: 0 }, { x: 0.5, y: 0.25, t: 500 }]);
  assert.ok(near(v.vx, 1) && near(v.vy, 0.5));
  assert.deepEqual(velocityOf([{ x: 0, y: 0, t: 0 }]), { vx: 0, vy: 0 });
  assert.equal(settleScale(0), 1);
  assert.equal(settleScale(SETTLE_MS), 1);
  const scales = Array.from({ length: 41 }, (_, i) => settleScale((SETTLE_MS * i) / 40));
  assert.ok(Math.max(...scales) > 1.05 && Math.min(...scales) < 0.99, 'up, and a little under');
});

test('rings, glows and thrown words come and go in their time', () => {
  const ring = rippleAt(RIPPLE_MS / 2, 50);
  assert.ok(ring.r > 25 && ring.r < 50 && ring.a > 0 && ring.a < 1);
  assert.equal(rippleAt(RIPPLE_MS, 50), null);
  assert.equal(rippleAt(-1, 50), null);
  for (let t = 0; t < 3000; t += 50) { const g = glowPulse(t); assert.ok(g >= 0.6 && g <= 1); }
  const word = thrownAt(THROW_MS / 2);
  assert.ok(word.dy < 0 && word.a === 1, 'risen, still whole');
  assert.equal(thrownAt(THROW_MS), null);
});

test('the field: lines lit by nearness, the quadrant the puck is in, the pad drawn in order', () => {
  assert.equal(gridGlow(0, 30), 1);
  assert.ok(gridGlow(30, 30) < 0.4 && gridGlow(90, 30) < 0.001);
  assert.equal(quadrantOf({ x: 0.2, y: 0.9 }), 'tl');
  assert.equal(quadrantOf({ x: 0.7, y: 0.1 }), 'br');
  for (const pos of [{ x: 0.1, y: 0.2 }, { x: 0.8, y: 0.7 }, { x: 0.3, y: 0.6 }]) {
    const w = cornerWeights(pos);
    const most = Object.entries(w).sort((a, b) => b[1] - a[1])[0][0];
    assert.equal(quadrantOf(pos), most, 'the quadrant is the corner the blend leans to most');
  }
  const start = drawOnAt(0, 6);
  assert.ok(start.frame === 0 && start.cross === 0 && start.puck === 0 && start.lines.every((p) => p === 0));
  const half = drawOnAt(DRAW_ON_MS * 0.5, 6);
  assert.ok(half.frame === 1 && half.lines[0] > half.lines[5], 'the frame first, the lines one after another');
  const done = drawOnAt(DRAW_ON_MS, 6);
  assert.ok(done.frame === 1 && done.cross === 1 && done.puck === 1 && done.lines.every((p) => p === 1));
  assert.equal(popScale(1), 1);
  assert.ok(Math.max(...Array.from({ length: 20 }, (_, i) => popScale(i / 20))) > 1, 'it pops past its size');
});

test('the corners show the blend the pad sends, and the readouts the values its ports send', () => {
  const control = createControl('VectorJoystick');
  Object.assign(control._children.Joystick, { x: 0.25, y: 0.75 });
  const ports = joystickPortValues(control);
  const w = cornerWeights({ x: 0.25, y: 0.75 });
  assert.deepEqual([w.tl, w.tr, w.bl, w.br], [ports.cornerTL, ports.cornerTR, ports.cornerBL, ports.cornerBR]);
  assert.ok(near(w.tl + w.tr + w.bl + w.br, 1));
  assert.equal(blendText(w.tl), '56%');
  assert.equal(axisText(0.25, true), '−0.50');
  assert.equal(axisText(0.75, true), '+0.50');
  assert.equal(axisText(0.5, true), '0.00');
  assert.equal(axisText(0.25, false), '25%');
  assert.equal(valuesText({ x: 0.25, y: 0.75 }, true, ['Cutoff', 'Res']), 'Cutoff −0.50  ·  Res +0.50');
});

test('the axes are named: the pad\'s own names, else what X and Y are bound to, else X and Y', () => {
  const control = createControl('VectorJoystick');
  assert.deepEqual(axisNames(control), ['X', 'Y']);
  control._children.DeviceBindings.bindings = [
    { kind: 'deviceParameter', port: 'x', parameterId: 'filter_cutoff', deviceRole: 'mainSynth' },
    midiControlBindingFrom({ message: 'cc', controller: 71, port: 'y' }),
  ];
  assert.deepEqual(axisNames(control), ['filter cutoff', 'CC 71']);
  control._children.Joystick.xName = 'Cutoff';
  assert.deepEqual(axisNames(control), ['Cutoff', 'CC 71']);
  control._children.DeviceBindings.enabled = false;
  assert.deepEqual(axisNames(control), ['Cutoff', 'Y'], 'bindings off: not what it is bound to');
});

test('a comet is a few outlines, one a level of opacity, tapering as the segments did and sharing their edges', async () => {
  const { trailRibbons, trailSegmentLook, TRAIL_LEVELS } = await import('../src/CE_Application/utils/joystickMotion.js');
  const pts = Array.from({ length: 48 }, (_, i) => ({ px: 100 + 40 * Math.cos(i / 8), py: 100 + 40 * Math.sin(i / 8), a: (i + 1) / 48 }));
  const runs = trailRibbons(pts, 'comet', 8);
  assert.equal(runs.length, TRAIL_LEVELS, 'one outline a level, not 47 lines');
  assert.deepEqual(runs.map((r) => r.level), [0, 1, 2, 3, 4, 5], 'oldest and faintest first');
  assert.ok(runs.every((r, i) => i === 0 || r.opacity > runs[i - 1].opacity), 'stronger toward the puck');
  // The head is as wide as the last segment was: the outline's first and last points about the newest point.
  const head = runs.at(-1).d.match(/-?[\d.]+,-?[\d.]+/g).map((p) => p.split(',').map(Number));
  const newest = pts.at(-1);
  const across = head.filter(([x, y]) => Math.hypot(x - newest.px, y - newest.py) < 5);
  assert.ok(across.length >= 2 && Math.abs(Math.hypot(across[0][0] - across[1][0], across[0][1] - across[1][1]) - trailSegmentLook('comet', 1, 8).w) < 0.2);
  // Each level ends where the next begins.
  for (let i = 1; i < runs.length; i += 1) {
    const prev = runs[i - 1].d.match(/-?[\d.]+,-?[\d.]+/g);
    const next = runs[i].d.match(/-?[\d.]+,-?[\d.]+/g);
    assert.ok(next.includes(prev[prev.length / 2 - 1]), 'a shared edge, no gap and no overlap');
  }
  assert.deepEqual(trailRibbons(pts.slice(0, 1), 'comet', 8), [], 'one point draws nothing');
  const still = trailRibbons([{ px: 5, py: 5, a: 0.5 }, { px: 5, py: 5, a: 0.6 }, { px: 9, py: 5, a: 0.9 }], 'ink', 8);
  assert.ok(still.every((r) => !/NaN/.test(r.d)), 'a point where it stood still is not a hole');
});
