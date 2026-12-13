// An Envelope that runs with the sound it describes (utils/envelopeMotion.js; the Components
// showcase's Envelope): its settings, its voice on the notes held, where the playhead is and on which
// stage, the demo's notes, and the shapes a morph, a ghost and a comet's tail are drawn from.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  createVoice, DEMO_NOTE, demoGate, demoNotes, envelopeMotionOf, envelopeRuns, envelopeTimeline, ghostOpacity,
  GHOST_FADE_MS, GHOST_HOLD_MS, heldPhase, mixPoints, mixSamples, morphProgress, sampleCurve, segmentAt, segmentStage,
  stepVoice, trailOf, TRAIL_MS, voicePosition,
} from '../src/CE_Application/utils/envelopeMotion.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';

const ADSR = [
  { id: 'a0', x: 0, y: 0, curve: 'linear' },
  { id: 'a1', x: 0.2, y: 1, curve: 'linear' },
  { id: 'a2', x: 0.4, y: 0.6, curve: 'linear' },
  { id: 'a3', x: 1, y: 0, curve: 'linear' },
];
const cfg = { sustainIndex: 2, timeMax: 1000 };
const tl = envelopeTimeline(ADSR, cfg);

test('every setting is off by default, the envelope drawing as it did, and a bad value is the default', () => {
  const motion = envelopeMotionOf(SECTION_DEFAULTS.Envelope);
  assert.deepEqual(motion, envelopeMotionOf({}));
  assert.equal(motion.playOn, 'off');
  assert.equal(motion.trace, 'dot');
  assert.equal(motion.morphMs, 0);
  assert.ok(Object.entries(motion).filter(([, v]) => typeof v === 'boolean').every(([, v]) => v === false));
  assert.equal(envelopeRuns(motion), false);
  const odd = envelopeMotionOf({ playOn: 'always', trace: 'sparkle', holdMode: 'bounce', morphMs: 9000, demo: 'yes' });
  assert.deepEqual([odd.playOn, odd.trace, odd.holdMode, odd.morphMs, odd.demo], ['off', 'dot', 'sustain', 2000, false]);
});

test('it runs on notes anywhere; its demo in Preview only, never where test signals are off (a plug-in)', () => {
  assert.equal(envelopeRuns(envelopeMotionOf({ playOn: 'notes' }), { testSignals: false }), true);
  assert.equal(envelopeRuns(envelopeMotionOf({ demo: true }), { testSignals: true }), true);
  assert.equal(envelopeRuns(envelopeMotionOf({ demo: true }), { testSignals: false }), false);
});

test('the timeline: the sustain point in time, a loop only when asked, and its width in ms', () => {
  assert.deepEqual(tl, { sustainX: 0.4, loop: null, timeMs: 1000, sustainIndex: 2 });
  assert.equal(envelopeTimeline(ADSR, { timeMax: 1 }).timeMs, 50, 'never shorter than 50 ms');
  assert.equal(envelopeTimeline(ADSR, {}).sustainX, null);
  // Loop while held: the loop region it marks, or its first point after the start to the sustain point.
  assert.deepEqual(envelopeTimeline(ADSR, { ...cfg, holdMode: 'loop' }).loop, { x0: 0.2, x1: 0.4 });
  assert.deepEqual(envelopeTimeline(ADSR, { ...cfg, holdMode: 'loop', loopEnabled: true, loopStart: 0, loopEnd: 2 }).loop, { x0: 0, x1: 0.4 });
  assert.equal(envelopeTimeline(ADSR, { holdMode: 'loop' }).loop, null, 'no sustain point, nothing to loop to');
});

test('held, the playhead runs at the envelope\'s own speed to the sustain point and waits; looped, it goes round', () => {
  assert.equal(heldPhase(tl, 100), 0.1);
  assert.equal(heldPhase(tl, 400), 0.4);
  assert.equal(heldPhase(tl, 5000), 0.4, 'waits at sustain');
  const free = envelopeTimeline(ADSR, {});
  assert.equal(heldPhase(free, 5000), 1, 'no sustain point: to the end');
  const loop = envelopeTimeline(ADSR, { ...cfg, holdMode: 'loop' });
  assert.ok(Math.abs(heldPhase(loop, 450) - 0.25) < 1e-9, 'past the loop\'s end, back to its start');
  assert.ok(Math.abs(heldPhase(loop, 650) - 0.25) < 1e-9, 'and round again');
});

test('the voice: a note starts it, the last one let go releases it from where it was, or from sustain', () => {
  let v = createVoice();
  assert.deepEqual(voicePosition(v, ADSR, tl, 0), { active: false, phase: 0, segment: 0, stage: 'end', holding: false });
  v = stepVoice(v, [60], 1000, tl);
  assert.equal(v.startAt, 1000);
  assert.equal(voicePosition(v, ADSR, tl, 1100).stage, 'attack');
  assert.equal(voicePosition(v, ADSR, tl, 1300).stage, 'decay');
  assert.deepEqual(voicePosition(v, ADSR, tl, 2000), { active: true, phase: 0.4, segment: 3, stage: 'sustain', holding: true });
  v = stepVoice(v, [], 2500, tl);
  assert.equal(v.releaseAt, 2500);
  assert.equal(v.releaseFrom, 0.4);
  const r = voicePosition(v, ADSR, tl, 2800);
  assert.equal(r.stage, 'release');
  assert.ok(Math.abs(r.phase - 0.7) < 1e-9);
  assert.equal(voicePosition(v, ADSR, tl, 3200).active, false, 'and it ends');
  // Let go in the attack: the release goes from the sustain point, as the level does.
  const early = stepVoice(stepVoice(createVoice(), [60], 0, tl), [], 100, tl);
  assert.equal(early.releaseFrom, 0.4);
});

test('a second note starts it again; with Legato, it carries on while a note is held', () => {
  const held = stepVoice(createVoice(), [60], 0, tl);
  assert.equal(stepVoice(held, [60, 67], 300, tl).startAt, 300);
  assert.equal(stepVoice(held, [60, 67], 300, tl, { legato: true }).startAt, 0);
  // Legato from silence is a note like any other.
  const after = stepVoice(stepVoice(held, [], 500, tl, { legato: true }), [64], 900, tl, { legato: true });
  assert.equal(after.startAt, 900);
  assert.equal(after.releaseAt, -1);
  // The same notes again change nothing.
  assert.deepEqual(stepVoice(held, [60], 400, tl), { ...held, held: [60] });
});

test('stages: a point\'s own name on a linked graph, else its shape; after sustain, release', () => {
  assert.deepEqual([1, 2, 3].map((i) => segmentStage(ADSR, i, 2)), ['attack', 'decay', 'release']);
  const dahdsr = [
    { x: 0, y: 0 }, { x: 0.1, y: 0 }, { x: 0.2, y: 1 }, { x: 0.3, y: 1 }, { x: 0.5, y: 0.5 }, { x: 1, y: 0 },
  ];
  assert.deepEqual([1, 2, 3, 4, 5].map((i) => segmentStage(dahdsr, i, 4)), ['delay', 'attack', 'hold', 'decay', 'release']);
  const linked = [{ id: 'start', x: 0, y: 0 }, { id: 'attack', x: 0.3, y: 1 }, { id: 'decay', x: 0.5, y: 0.6 }, { id: 'sustain', x: 0.7, y: 0.6 }, { id: 'release', x: 1, y: 0 }];
  assert.equal(segmentStage(linked, 3, 3), 'hold', 'a stage named sustain is its shape: flat at a level');
  assert.equal(segmentStage(linked, 4, 3), 'release');
  assert.equal(segmentStage(ADSR, 9, 2), 'end');
  assert.deepEqual([0, 0.1, 0.2, 0.3, 0.99, 1].map((p) => segmentAt(ADSR, p)), [1, 1, 2, 2, 3, 3]);
});

test('without a sustain point it runs to the end and stops, held or not', () => {
  const free = envelopeTimeline(ADSR, { timeMax: 1000 });
  const v = stepVoice(createVoice(), [60], 0, free);
  assert.equal(voicePosition(v, ADSR, free, 500).holding, false);
  assert.equal(voicePosition(v, ADSR, free, 1200).active, false);
});

test('the demo: a long note held at sustain with a second over it, a rest for the release, a short note, a rest', () => {
  const toSustain = 400;
  const long = toSustain + 1400;
  assert.deepEqual(demoNotes(0, tl), [DEMO_NOTE]);
  assert.deepEqual(demoNotes(toSustain + 600, tl), [DEMO_NOTE, DEMO_NOTE + 7], 'the second note overlaps');
  assert.deepEqual(demoNotes(long + 10, tl), [], 'both let go');
  const release = 600 + 500;
  assert.deepEqual(demoNotes(long + release + 10, tl), [DEMO_NOTE + 4], 'the short note');
  const short = Math.max(120, toSustain * 0.35);
  assert.equal(demoGate(long + release + short + 10, tl), false);
  const cycle = long + release + short + release;
  assert.deepEqual(demoNotes(cycle + 5, tl), demoNotes(5, tl), 'and round again');
  // Played through a voice, the short note is let go before the sustain point.
  let v = createVoice();
  const stagesSeen = new Set();
  for (let t = 0; t < cycle; t += 10) {
    v = stepVoice(v, demoNotes(t, tl), t, tl);
    const at = voicePosition(v, ADSR, tl, t);
    if (at.active) stagesSeen.add(at.stage);
  }
  assert.deepEqual([...stagesSeen].sort(), ['attack', 'decay', 'release', 'sustain']);
});

test('shapes: sampled, mixed, eased; a ghost held then fading; a comet\'s tail of the last moments', () => {
  const samples = sampleCurve(ADSR, 11);
  assert.equal(samples.length, 11);
  assert.equal(samples[0], 0);
  assert.equal(samples[2], 1);
  assert.deepEqual(mixSamples([0, 0], [1, 0.5], 0.5), [0.5, 0.25]);
  assert.deepEqual(mixSamples(null, [1, 0.5], 0.5), [1, 0.5], 'nothing to come from: the new shape');
  const moved = ADSR.map((p, i) => (i === 2 ? { ...p, y: 0.2 } : p));
  assert.ok(Math.abs(mixPoints(ADSR, moved, 0.5)[2].y - 0.4) < 1e-9);
  assert.equal(mixPoints(ADSR, ADSR.slice(0, 3), 0.5).length, 3, 'a point added or taken away: the new shape');
  assert.equal(morphProgress(0, 280), 0);
  assert.equal(morphProgress(280, 280), 1);
  assert.ok(morphProgress(70, 280) > 0.25, 'eased out: quick, then settling');
  assert.equal(morphProgress(10, 0), 1);
  assert.equal(ghostOpacity(0), 0.55);
  assert.equal(ghostOpacity(GHOST_HOLD_MS - 1), 0.55);
  assert.ok(Math.abs(ghostOpacity(GHOST_HOLD_MS + GHOST_FADE_MS / 2) - 0.275) < 1e-9);
  assert.equal(ghostOpacity(GHOST_HOLD_MS + GHOST_FADE_MS), 0);
  const tail = trailOf([{ at: 1000 }, { at: 1000 - TRAIL_MS / 2 }, { at: 1000 - TRAIL_MS - 1 }], 1000);
  assert.deepEqual(tail.map((p) => p.alpha), [0.5], 'the newest is the playhead itself; the oldest gone');
});
