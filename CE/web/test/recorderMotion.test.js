// recorderMotion.test.js — the Recorder's motion as numbers (utils/recorderMotion.js): the Demo's takes
// (one played back, one counted in, recorded, played and overdubbed) and how a hand takes them over; what
// sounds under the playhead, what starts, the seam; the rim, the layers, the contour, the stalks. What it
// draws is held in a browser by browser-checks/recorderShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  RECORDER_DEMOS, RECORDER_MOTION_SWITCHES, RECORD_LAPS, DEMO_TAKE, DEMO_RESUME_MS, THROW_MS, SEAM_MS,
  recorderMotionOf, recorderMoves, playDemoAt, recordDemoAt, demoPlays, sounding, notesStarted, lapped, noteText, thrownAt,
  flashAt, rimAt, passAlpha, contourOf, stalkOf,
} from '../src/CE_Application/utils/recorderMotion.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { normalizeEvents } from '../src/CE_Application/utils/noteRecorderLayout.js';

test('every setting is off by default, and a recorder with none of it on draws as it always has', () => {
  assert.equal(recorderMoves(recorderMotionOf({})), false);
  assert.equal(recorderMotionOf({ demo: 'loop' }).demo, 'off');
  assert.equal(recorderMoves(recorderMotionOf({ demo: 'record' })), true);
  assert.equal(recorderMoves(recorderMotionOf({ contour: 'yes' })), false, 'a switch is true or it is off');
  const fresh = createControl('Recorder')._children.Recorder;
  assert.equal(recorderMoves(recorderMotionOf(fresh)), false);
  for (const key of [...RECORDER_MOTION_SWITCHES, 'demo']) assert.ok(key in fresh, `${key} is in the section`);
  assert.deepEqual(RECORDER_DEMOS, ['off', 'play', 'record']);
});

test('the Demo\'s take is a take the recorder would keep as it is', () => {
  assert.deepEqual(normalizeEvents(DEMO_TAKE).map((e) => [e.t, e.note]), [...DEMO_TAKE].sort((a, b) => a.t - b.t || a.note - b.note).map((e) => [e.t, e.note]));
  assert.deepEqual([...new Set(DEMO_TAKE.map((e) => e.pass))], [0, 1], 'two passes');
});

test('the Play demo plays its take round the loop, the playhead its own', () => {
  const a = playDemoAt(750, 3);
  assert.deepEqual([a.state, a.playing, a.lap], ['idle', true, 0]);
  assert.ok(Math.abs(a.phase - 0.25) < 1e-9);
  assert.equal(a.events.length, DEMO_TAKE.length);
  assert.equal(playDemoAt(3750, 3).lap, 1);
});

test('the Record demo counts in, records a pass as the playhead reaches each note, plays, overdubs, plays, and starts again', () => {
  assert.deepEqual(RECORD_LAPS, ['armed', 'recording', 'idle', 'overdub', 'idle']);
  const counting = recordDemoAt(100, 3);
  assert.deepEqual([counting.state, counting.playing, counting.countLeft, counting.events.length], ['armed', false, 4, 0]);
  assert.equal(recordDemoAt(2500, 3).countLeft, 1, 'four beats to a lap, counting down');
  const rec = recordDemoAt(3000 + 1500 + 10, 3);
  assert.equal(rec.state, 'recording');
  assert.ok(rec.events.every((e) => e.pass === 0 && e.t <= rec.phase), 'only what the playhead has reached');
  assert.ok(rec.events.length > 0 && rec.events.length < 8);
  assert.deepEqual(rec.growing.map((e) => e.note), [70], 'the long note being held, cut at the playhead');
  assert.ok(Math.abs(rec.growing[0].t + rec.growing[0].dur - rec.phase) < 0.005, 'cut at the playhead (a note just begun drawn a hair long)');
  assert.equal(recordDemoAt(6000 + 10, 3).events.length, 8, 'its pass played back whole');
  const dub = recordDemoAt(9000 + 2000, 3);
  assert.equal(dub.state, 'overdub');
  assert.ok(dub.events.filter((e) => e.pass === 0).length === 8 && dub.events.some((e) => e.pass === 1));
  assert.equal(recordDemoAt(12000 + 10, 3).events.length, 12, 'both passes');
  assert.deepEqual(recordDemoAt(15000 + 10, 3).events, [], 'and again from nothing');
});

test('a hand arming the recorder takes the Demo over, and it plays again a while after', () => {
  assert.equal(demoPlays(5000, -1), true);
  assert.equal(demoPlays(5000, -1, true), false);
  assert.equal(demoPlays(5000, 4000), false);
  assert.equal(demoPlays(4000 + DEMO_RESUME_MS, 4000), true);
});

test('what sounds under the playhead, what starts, round the seam; the seam itself', () => {
  assert.equal(sounding({ t: 0.5, dur: 0.18 }, 0.6), true);
  assert.equal(sounding({ t: 0.5, dur: 0.18 }, 0.7), false);
  assert.equal(sounding({ t: 0.95, dur: 0.1 }, 0.02), true, 'held across the seam');
  assert.deepEqual(notesStarted(DEMO_TAKE, 0.2, 0.3).map((e) => e.note), [67]);
  assert.deepEqual(notesStarted(DEMO_TAKE, 0.95, 0.07).map((e) => e.note).sort(), [60, 72], 'round the seam');
  assert.deepEqual(notesStarted(DEMO_TAKE, 0.3, 0.3), []);
  assert.equal(lapped(0.97, 0.02), true);
  assert.equal(lapped(0.2, 0.3), false);
  assert.match(noteText(61, true), /^D.4$/, 'as the gutter writes it');
});

test('a word thrown, a flash; the rim swelling while recording, blinking while armed; layers; the contour; the stalks', () => {
  const t = thrownAt(10);
  assert.ok(t.a === 1 && thrownAt(THROW_MS * 0.8).dy < t.dy);
  assert.equal(thrownAt(THROW_MS), null);
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(SEAM_MS), 0);
  assert.equal(rimAt(500, 'idle'), 0);
  assert.deepEqual([rimAt(100, 'armed'), rimAt(500, 'armed')], [1, 0.25]);
  const rec = [0, 150, 300, 450].map((ms) => rimAt(ms, 'recording'));
  assert.ok(rec.every((v) => v >= 0.1 && v <= 1) && new Set(rec.map((v) => v.toFixed(2))).size > 2);
  assert.equal(passAlpha(1, 1), 1);
  assert.ok(passAlpha(0, 1) < 1 && passAlpha(0, 5) === 0.25);
  const line = contourOf([{ t: 0.5, note: 60 }, { t: 0, note: 64 }, { t: 0, note: 67 }]);
  assert.deepEqual(line.map((e) => [e.t, e.note]), [[0, 67], [0.5, 60]], 'in time, the highest of a chord');
  assert.ok(stalkOf(127) === 1 && stalkOf(64) < stalkOf(100) && stalkOf(1) >= 0.08);
});
