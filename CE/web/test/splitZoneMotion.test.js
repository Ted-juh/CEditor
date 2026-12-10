// The Split Zone's motion as numbers (utils/splitZoneMotion.js; docs/design/component-presets.md, The Split
// Zone): what its settings read as, what the Demos play or drag, the route written short, where a transposed
// note lands, the split points, and when a hand takes the Demo over.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  SPLIT_DEMOS, splitMotionOf, splitMoves, playDemoAt, splitShiftAt, shiftedSplits, demoPlays, flashAt, thrownAt, routeText, landingNote,
  splitPoints, NOTE_MS, HOLD_MS, SPLIT_REACH, SPLIT_MS, DEMO_RESUME_MS, THROW_MS,
} from '../src/CE_Application/utils/splitZoneMotion.js';

const ZONES = [{ id: 'a', lowNote: 36, highNote: 59, enabled: true }, { id: 'b', lowNote: 60, highNote: 96, enabled: true }];

test('its settings: each switch true or false, a Demo a known word; none of it moves a splitter that has none', () => {
  assert.deepEqual(SPLIT_DEMOS, ['off', 'play', 'split']);
  assert.equal(splitMoves(splitMotionOf({})), false);
  assert.equal(splitMotionOf({ demo: 'layer' }).demo, 'off');
  for (const key of ['routeLines', 'bandFlash', 'channelThrown', 'landing', 'edgeMarks', 'zoneTint', 'bandCounts']) {
    assert.ok(splitMoves(splitMotionOf({ [key]: true })), key);
  }
});

test('Play: a note in each zone in turn, inside it, held a moment, a gap between', () => {
  const seen = [];
  for (let k = 0; k < 8; k += 1) {
    const at = playDemoAt(k * NOTE_MS + 5, ZONES);
    const z = ZONES[at.zone];
    assert.equal(at.zone, k % 2, `${k}: the zones in turn`);
    assert.ok(at.note >= z.lowNote && at.note <= z.highNote, `${k}: ${at.note} inside ${z.lowNote}-${z.highNote}`);
    seen.push(at.note);
  }
  assert.ok(new Set(seen).size >= 6, 'not one note over and over');
  assert.equal(playDemoAt(HOLD_MS + 5, ZONES).note, null, 'a gap between');
  assert.equal(playDemoAt(0, [{ ...ZONES[0], enabled: false }, ZONES[1]]).zone, 1, 'a zone off plays nothing');
  assert.equal(playDemoAt(0, []).note, null);
});

test('Split: the split point swung either side and back, each zone kept a note wide', () => {
  const shifts = Array.from({ length: 20 }, (_, k) => splitShiftAt((k * SPLIT_MS) / 20));
  assert.equal(Math.max(...shifts), SPLIT_REACH);
  assert.equal(Math.min(...shifts), -SPLIT_REACH);
  const moved = shiftedSplits(ZONES, 4);
  assert.deepEqual(moved.edges, [63]);
  assert.equal(moved.zones[0].highNote, 63);
  assert.equal(moved.zones[1].lowNote, 64);
  assert.equal(ZONES[0].highNote, 59, 'the zones themselves untouched');
  const squeezed = shiftedSplits([{ id: 'a', lowNote: 36, highNote: 40 }, { id: 'b', lowNote: 41, highNote: 42 }], 10);
  assert.ok(squeezed.zones[1].lowNote <= squeezed.zones[1].highNote, 'never inside out');
  assert.deepEqual(shiftedSplits([{ lowNote: 36, highNote: 50 }, { lowNote: 60, highNote: 70 }], 3).edges, [], 'no two meet: nothing moves');
});

test('a key down or a split point held takes the Demo over, and two seconds after it lets go the Demo plays again', () => {
  assert.equal(demoPlays(10, -1, true), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS - 1, 100), false);
  assert.equal(demoPlays(100 + DEMO_RESUME_MS, 100), true);
});

test('Route: written short; where a transposed note lands (not when it stays, or falls off); a flash and a thrown word', () => {
  assert.equal(routeText({ channel: 2, transpose: 0 }), 'ch2');
  assert.equal(routeText({ channel: 1, transpose: -12 }), 'ch1 −12');
  assert.equal(routeText({ channel: 3, transpose: 7 }), 'ch3 +7');
  assert.equal(landingNote({ transpose: -12 }, 50, 36, 96), 38);
  assert.equal(landingNote({ transpose: 0 }, 50, 36, 96), null, 'not transposed: nothing to mark');
  assert.equal(landingNote({ transpose: -24 }, 50, 36, 96), null, 'off the keyboard drawn');
  assert.equal(flashAt(0), 1);
  assert.ok(thrownAt(THROW_MS * 0.8).dy < thrownAt(10).dy);
  assert.equal(thrownAt(THROW_MS), null);
});

test('Zones: the split points, once each, in order', () => {
  assert.deepEqual(splitPoints(ZONES), [59]);
  assert.deepEqual(splitPoints([{ lowNote: 72, highNote: 96 }, { lowNote: 36, highNote: 59 }, { lowNote: 60, highNote: 71 }]), [59, 71]);
  assert.deepEqual(splitPoints([{ lowNote: 36, highNote: 70 }, { lowNote: 60, highNote: 96 }]), [], 'overlapping layers: no split point');
});
