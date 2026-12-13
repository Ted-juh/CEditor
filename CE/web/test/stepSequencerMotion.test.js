// stepSequencerMotion.test.js — the Step Sequencer's motion as numbers (utils/stepSequencerMotion.js):
// the Demo's walk in every direction, when it comes round, the glide and the comet, a step as it
// plays, the grid's beats and cycle, the words, and the hand's edits. What it draws is held in a
// browser by browser-checks/stepSequencerShowcase.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  STEP_PLAYHEAD_STYLES, STEP_TRIGGERS, FLASH_MS, POP_MS, RIPPLE_MS, ROW_LIGHT_MS, SWEEP_MS, THROW_MS, EDIT_POP_MS, PAINT_TRAIL_MS,
  GLIDE_MS, COMET_STEPS,
  stepMotionOf, stepMotionMoves, demoStepAt, cameRound, glideAt, cometAlpha, triggerAt, rowLightAt, beatFlashAt, downbeatAt,
  sweepAt, velocityShare, thrownAt, stepCountText, barBeatText, noteText, editPopAt, paintTrailAt, patternChanges,
} from '../src/CE_Application/utils/stepSequencerMotion.js';
import { advanceStep } from '../src/CE_Application/utils/stepSequencerLayout.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const near = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

test('every setting is off by default, and a sequencer with none of it on draws as it always has', () => {
  const motion = stepMotionOf({});
  assert.equal(stepMotionMoves(motion), false);
  assert.deepEqual([motion.playheadStyle, motion.trigger], ['column', 'none']);
  assert.equal(stepMotionOf({ playheadStyle: 'laser', trigger: 'boom' }).playheadStyle, 'column', 'an unknown word is the default');
  assert.equal(stepMotionMoves(stepMotionOf({ playheadStyle: 'ring' })), true);
  assert.equal(stepMotionMoves(stepMotionOf({ trigger: 'flash' })), true);
  assert.equal(stepMotionMoves(stepMotionOf({ demo: true })), true);
  const fresh = createControl('StepSequencer')._children.StepSequencer;
  assert.equal(stepMotionMoves(stepMotionOf(fresh)), false);
  for (const key of Object.keys(motion)) assert.ok(key in fresh, `${key} is in the section`);
  assert.equal(fresh.editable, true, 'steps are switched by hand unless turned off');
  assert.deepEqual(STEP_PLAYHEAD_STYLES, ['column', 'line', 'ring']);
  assert.deepEqual(STEP_TRIGGERS, ['none', 'flash', 'pop', 'ripple', 'decay']);
});

test('the Demo walks as the sequencer would, a step every so many ms, in each direction', () => {
  const walk = (direction, n = 40, steps = 8) => Array.from({ length: n }, (_, i) => demoStepAt(i * 100 + 10, steps, 100, direction).step);
  assert.deepEqual(walk('forward', 10), [0, 1, 2, 3, 4, 5, 6, 7, 0, 1]);
  assert.deepEqual(walk('reverse', 10), [7, 6, 5, 4, 3, 2, 1, 0, 7, 6]);
  // Ping-pong turns at the ends without playing them twice, as advanceStep does.
  assert.deepEqual(walk('pingpong', 16), [0, 1, 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2, 1, 0, 1]);
  // From the first step on, the same walk the real run takes (advanceStep).
  let state = { forward: true }; let at = 0; const real = [0];
  for (let i = 1; i < 16; i += 1) { const next = advanceStep(at, 8, 'pingpong', state); at = next.position; state = { forward: next.forward }; real.push(at); }
  assert.deepEqual(walk('pingpong', 16), real);
  const random = walk('random', 200);
  assert.ok(random.every((s, i) => i === 0 || s !== random[i - 1]), 'never the same step twice running');
  assert.ok(new Set(random).size === 8, 'and every step in time');
  assert.deepEqual(walk('random', 50), random.slice(0, 50), 'the same walk each time it is drawn');
  const { step, count, into } = demoStepAt(1050, 16, 100, 'forward');
  assert.deepEqual([step, count], [10, 10]);
  assert.ok(near(into, 0.5));
  assert.equal(demoStepAt(5000, 1, 100).step, 0, 'one step is always that step');
});

test('it comes round where each direction starts again', () => {
  assert.equal(cameRound(15, 0, 16), true);
  assert.equal(cameRound(3, 4, 16), false);
  assert.equal(cameRound(null, 0, 16), true, 'the first step of a run is a downbeat');
  assert.equal(cameRound(0, 15, 16, 'reverse'), true);
  assert.equal(cameRound(0, 1, 16, 'pingpong'), true);
  assert.equal(cameRound(14, 15, 16, 'pingpong'), false);
  assert.equal(cameRound(3, 0, 16, 'random'), false, 'a random walk has no cycle to mark');
});

test('the playhead glides only between neighbours, and the comet fades over its steps', () => {
  assert.equal(glideAt(3, 4, 0, 125), 3);
  assert.ok(glideAt(3, 4, 30, 125) > 3 && glideAt(3, 4, 30, 125) < 4);
  assert.equal(glideAt(3, 4, GLIDE_MS, 125), 4);
  assert.equal(glideAt(4, 3, 1000, 125), 3, 'reverse glides too');
  assert.equal(glideAt(15, 0, 10, 125), 0, 'a wrap jumps: sliding back across the grid would read as going back');
  assert.equal(glideAt(null, 5, 10, 125), 5);
  assert.ok(glideAt(3, 4, 40, 60) === 4, 'never longer than a share of a fast step');
  assert.equal(cometAlpha(0, 100), 1);
  assert.ok(near(cometAlpha(200, 100), 1 - 2 / COMET_STEPS));
  assert.equal(cometAlpha(COMET_STEPS * 100, 100), 0);
});

test('a step as it plays: flash, pop, ripple and decay, each over and gone', () => {
  assert.equal(triggerAt('none', 10), null);
  const flash = triggerAt('flash', FLASH_MS / 2);
  assert.ok(flash.flash > 0 && flash.flash < 1 && flash.scale === 1);
  assert.equal(triggerAt('flash', FLASH_MS), null);
  const pops = Array.from({ length: 20 }, (_, i) => triggerAt('pop', (POP_MS * i) / 20).scale);
  assert.ok(Math.max(...pops) > 1.2 && pops[0] === 1);
  assert.equal(triggerAt('pop', POP_MS), null);
  const ring = triggerAt('ripple', RIPPLE_MS / 2).ring;
  assert.ok(ring.reach > 0.4 && ring.reach < 0.9 && ring.alpha > 0 && ring.alpha < 1);
  assert.equal(triggerAt('ripple', RIPPLE_MS), null);
  assert.ok(triggerAt('decay', 100, 200).flash > triggerAt('decay', 150, 200).flash, 'decay fades over the gate');
  assert.equal(triggerAt('decay', 200, 200), null);
  assert.equal(triggerAt('flash', -5), null, 'not before it played');
  assert.equal(rowLightAt(0), 1);
  assert.equal(rowLightAt(ROW_LIGHT_MS), 0);
});

test('the grid: beat lines and step one glow and fade, a wash sweeps across, cells as tall as they are hard', () => {
  assert.equal(beatFlashAt(0), 1);
  assert.equal(beatFlashAt(-1), 0);
  assert.ok(beatFlashAt(100) < 1 && beatFlashAt(100) > 0);
  assert.equal(downbeatAt(0), 1);
  const early = sweepAt(SWEEP_MS * 0.2);
  const late = sweepAt(SWEEP_MS * 0.8);
  assert.ok(early.front < late.front && early.alpha > late.alpha, 'its front moves across as it fades');
  assert.equal(sweepAt(SWEEP_MS), null);
  assert.ok(near(velocityShare(127), 1) && near(velocityShare(1), 0.25));
  assert.ok(velocityShare(64) > velocityShare(32));
});

test('words: the step, the bar and beat, and the notes, thrown and gone', () => {
  assert.equal(stepCountText(4, 16), '5 / 16');
  assert.equal(barBeatText(0, 0, 4, 16), '1.1.1');
  assert.equal(barBeatText(5, 5, 4, 16), '1.2.2');
  assert.equal(barBeatText(16, 0, 4, 16), '2.1.1', 'the bar counts the times round');
  assert.equal(barBeatText(37, 15, 4, 16), '3.4.4');
  assert.deepEqual([noteText(36), noteText(38), noteText(42), noteText(60)], ['C2', 'D2', 'F♯2', 'C4']);
  const word = thrownAt(THROW_MS / 2);
  assert.ok(word.dy < 0 && word.a <= 1);
  assert.equal(thrownAt(THROW_MS), null);
});

test('the hand: a step switched pops or shrinks away, a run painted is outlined a moment', () => {
  const on = Array.from({ length: 10 }, (_, i) => editPopAt((EDIT_POP_MS * i) / 10, true).scale);
  assert.ok(Math.max(...on) > 1.2);
  const off = editPopAt(EDIT_POP_MS / 2, false);
  assert.ok(off.scale < 1 && off.ghost > 0 && off.ghost < 1);
  assert.equal(editPopAt(EDIT_POP_MS, true), null);
  assert.equal(paintTrailAt(0), 1);
  assert.equal(paintTrailAt(PAINT_TRAIL_MS), 0);
  assert.deepEqual(patternChanges({ 't0:1': { on: true } }, { 't0:1': { on: true }, 't0:2': { on: true } }), [{ key: 't0:2', on: true }]);
  assert.deepEqual(patternChanges({ 't0:1': { on: true, velocity: 90 } }, { 't0:1': { on: true, velocity: 50 } }), [], 'a velocity is not a switch');
  assert.deepEqual(patternChanges({ 't0:1': { on: true } }, {}), [{ key: 't0:1', on: false }]);
});
