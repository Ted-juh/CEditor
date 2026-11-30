// The Constellation's motion as numbers (utils/constellationMotion.js; docs/design/component-presets.md, The
// Constellation): what its settings read as, where a Demo puts the probe, the path and ripples it leaves,
// the twinkle, the flashes and the thrown names, and when a hand takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  CONSTELLATION_DEMOS, constellationMotionOf, constellationMoves, driftAt, tourAt, demoPlays, pushTrail, rippleDue, ringAt,
  flashAt, twinkleAt, thrownAt, linkPulseAt, DEMO_RESUME_MS, DRIFT_MS, TOUR_MOVE_MS, TOUR_SLOT_MS, TRAIL_MS, RIPPLE_MS, RIPPLE_STEP,
  THROW_MS, FLASH_MS,
} from '../src/CE_Application/utils/constellationMotion.js';
import { wanderPos } from '../src/CE_Application/utils/constellationLayout.js';

test('its settings: each switch true or false, a Demo a known word; none of it moves a map that has none', () => {
  assert.deepEqual(CONSTELLATION_DEMOS, ['off', 'drift', 'tour']);
  const none = constellationMotionOf({});
  assert.equal(constellationMoves(none), false);
  assert.equal(constellationMotionOf({ demo: 'orbit' }).demo, 'off');
  assert.equal(constellationMotionOf({ twinkle: 'yes' }).twinkle, false);
  for (const key of ['probeTrail', 'probeRipple', 'blendLines', 'recallFlash', 'twinkle', 'weightHalo', 'nameThrown', 'targetBars', 'linkPulse']) {
    assert.ok(constellationMoves(constellationMotionOf({ [key]: true })), key);
  }
  assert.ok(constellationMoves(constellationMotionOf({ demo: 'tour' })));
});

test('Drift: the map\'s own wander, slower, going round in its own time and staying on the map', () => {
  assert.deepEqual(driftAt(0), wanderPos(0));
  assert.deepEqual(driftAt(DRIFT_MS / 4), wanderPos(0.25));
  assert.deepEqual(driftAt(DRIFT_MS * 1.25), driftAt(DRIFT_MS * 0.25), 'round again');
  for (let t = 0; t < DRIFT_MS; t += 250) {
    const p = driftAt(t);
    assert.ok(p.x >= 0 && p.x <= 1 && p.y >= 0 && p.y <= 1, `${t}: ${p.x}, ${p.y}`);
  }
});

test('Tour: a hand carries the probe from where it was to a star, rests on it, then on to another', () => {
  const stars = [{ x: 0.1, y: 0.1 }, { x: 0.9, y: 0.2 }, { x: 0.5, y: 0.9 }, { x: 0.2, y: 0.7 }, { x: 0.8, y: 0.8 }];
  const start = { x: 0.5, y: 0.5 };
  const first = tourAt(0, stars, start);
  assert.ok(first.carrying);
  assert.ok(Math.hypot(first.x - start.x, first.y - start.y) < 1e-9, 'from where the probe was');
  const rest = tourAt(TOUR_MOVE_MS + 10, stars, start);
  assert.equal(rest.carrying, false);
  assert.ok(Math.hypot(rest.x - stars[rest.star].x, rest.y - stars[rest.star].y) < 1e-9, 'on its star');
  const visited = new Set();
  let prev = -1;
  for (let k = 0; k < 10; k += 1) {
    const at = tourAt(k * TOUR_SLOT_MS + TOUR_MOVE_MS + 1, stars, start);
    assert.notEqual(at.star, prev, `${k}: a star that is not the one before`);
    prev = at.star;
    visited.add(at.star);
  }
  assert.equal(visited.size, stars.length, 'every star in turn');
  // Mid-carry, lifted off the straight line between them (an arc), never off the map.
  const mid = tourAt(TOUR_SLOT_MS + TOUR_MOVE_MS / 2, stars, start);
  assert.ok(mid.carrying && mid.x >= 0 && mid.x <= 1 && mid.y >= 0 && mid.y <= 1);
  assert.deepEqual(tourAt(500, [], start), { x: 0.5, y: 0.5, star: -1, carrying: false }, 'no stars: the probe stays');
});

test('a hand on the probe or a star takes the Demo over, and two seconds after it lets go the Demo moves it again', () => {
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000, -1, true), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});

test('Trail: the probe\'s path, kept for a while and no longer; a probe standing still adds nothing', () => {
  let trail = [];
  for (let i = 0; i < 20; i += 1) trail = pushTrail(trail, i * 100, { x: i * 0.02, y: 0.5 });
  assert.ok(trail.every((h) => 1900 - h.t <= TRAIL_MS));
  assert.equal(trail.at(-1).x, 19 * 0.02);
  const still = pushTrail(trail, 2000, { x: 19 * 0.02, y: 0.5 });
  assert.equal(still.length, trail.filter((h) => 2000 - h.t <= TRAIL_MS).length, 'standing still');
});

test('Ripple: one each time the probe has gone far enough, spreading and fading, then gone', () => {
  assert.equal(rippleDue(null, { x: 0, y: 0 }), true);
  assert.equal(rippleDue({ x: 0, y: 0 }, { x: RIPPLE_STEP / 2, y: 0 }), false);
  assert.equal(rippleDue({ x: 0, y: 0 }, { x: RIPPLE_STEP, y: 0 }), true);
  const a = ringAt(50);
  const b = ringAt(RIPPLE_MS / 2);
  assert.ok(b.r > a.r && b.a < a.a);
  assert.equal(ringAt(RIPPLE_MS), null);
  assert.equal(ringAt(-1), null, 'nothing before it starts');
});

test('the recall: a flash and a thrown name, each over and gone', () => {
  assert.equal(flashAt(0), 1);
  assert.ok(flashAt(FLASH_MS / 2) < 1 && flashAt(FLASH_MS / 2) > 0);
  assert.equal(flashAt(FLASH_MS), 0);
  const up = thrownAt(THROW_MS * 0.7);
  assert.ok(up.dy < thrownAt(50).dy && up.a < 1, 'rising and fading');
  assert.equal(thrownAt(THROW_MS), null);
});

test('Twinkle: each star at a pace of its own; Link pulse: light along each link, at its own place', () => {
  const run = (i) => Array.from({ length: 40 }, (_, k) => twinkleAt(k * 50, i).scale.toFixed(3)).join();
  assert.notEqual(run(0), run(1));
  for (let t = 0; t < 4000; t += 70) {
    const k = twinkleAt(t, 3);
    assert.ok(k.scale >= 0.85 && k.scale <= 1.2 && k.glow >= 0.25 && k.glow <= 0.8);
  }
  assert.notEqual(linkPulseAt(0, 0), linkPulseAt(0, 1));
  for (let t = 0; t < 5000; t += 90) assert.ok(linkPulseAt(t, 2) >= 0 && linkPulseAt(t, 2) < 1);
});
