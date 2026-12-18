// sceneClock.test.js — scenes whose playhead is a gesture: a value, a drag, the wheel, the pointer
// (utils/sceneClock.js, utils/sceneRuntime.js; the Animation Designer, step 5c).

import test from 'node:test';
import assert from 'node:assert/strict';

import { along, createClockState, clockInput, clockStep } from '../src/CE_Application/utils/sceneClock.js';
import { cleanClock, cleanScene } from '../src/CE_Application/utils/sceneFormat.js';
import { createSceneRuntime, sceneListeners, sceneWaitsFor } from '../src/CE_Application/utils/sceneRuntime.js';

const clock = (over = {}) => cleanClock({ source: 'drag', controlId: 'knob', follow: 'exact', ...over });
const near = (actual, expected, within = 1e-3, message = '') => assert.ok(Math.abs(actual - expected) <= within, `${message} ${actual} is not ${expected}`);
/** Run a clock's frames for `ms`, 16 at a time; returns how many frames it still moved. */
function run(state, c, ms, options) {
  let moving = 0;
  for (let t = 0; t < ms; t += 16) if (clockStep(state, c, 16, options)) moving += 1;
  return moving;
}

test('a clock is stored only when something other than time drives the scene', () => {
  assert.equal(cleanClock(null), null);
  assert.equal(cleanClock({ source: 'time' }), null);
  assert.equal(cleanClock({ source: 'nonsense' }), null);
  assert.deepEqual(cleanClock({ source: 'drag', controlId: 'k' }),
    { source: 'drag', controlId: 'k', span: 130, direction: 'up', follow: 'smooth', release: 'stay' });
  assert.equal(cleanClock({ source: 'wheel', controlId: 'k' }).span, 10, 'ten notches end to end');
  assert.equal(cleanClock({ source: 'drag', span: 99999 }).span, 20000, 'a drag as long as twenty thousand pixels (the owner, 2026-12-03)');
  assert.equal(cleanClock({ source: 'drag', span: 12000 }).span, 12000);
  assert.equal(cleanClock({ source: 'wheel', span: 99999 }).span, 4000, 'the wheel still four thousand notches');
  assert.equal(cleanClock({ source: 'drag', span: -3 }).span, 130);
  const scene = cleanScene({ id: 's', name: 'S', length: 800, clips: [], clock: { source: 'value', controlId: 'k', follow: 'spring' } });
  assert.equal(scene.clock.source, 'value');
  assert.equal(scene.clock.follow, 'spring');
  assert.equal('clock' in cleanScene({ id: 't', name: 'T', length: 800, clips: [] }), false, 'a scene played by time carries no clock');
});

test('a drag moves the playhead by how far it went the way the clock runs', () => {
  assert.equal(along(3, -40, 'up'), 40);
  assert.equal(along(3, 40, 'down'), 40);
  assert.equal(along(-25, 9, 'left'), 25);
  assert.equal(along(25, 9, 'right'), 25);
  const c = clock();
  const state = createClockState();
  assert.equal(clockInput(state, c, 'drag', { dx: 0, dy: -65 }), false, 'no press, no drag');
  clockInput(state, c, 'press');
  clockInput(state, c, 'drag', { dx: 0, dy: -65 });
  assert.equal(state.target, 0.5, 'half the span, half the scene');
  assert.equal(state.shown, 0.5, 'exact: at once');
  clockInput(state, c, 'drag', { dx: 0, dy: -400 });
  assert.equal(state.target, 1, 'held at the end');
  clockInput(state, c, 'release', { vx: 0, vy: 0 });
  clockInput(state, c, 'press');
  clockInput(state, c, 'drag', { dx: 0, dy: 26 });
  near(state.target, 0.8, 1e-9, 'a second drag starts where the first left it');
});

test('let go, a drag stays, springs back, or carries on with its speed', () => {
  const back = clock({ release: 'back' });
  const s1 = createClockState();
  clockInput(s1, back, 'press');
  clockInput(s1, back, 'drag', { dx: 0, dy: -100 });
  clockInput(s1, back, 'release', { vx: 0, vy: 0 });
  assert.equal(s1.target, 0, 'back to the start');

  const carry = clock({ release: 'carry', span: 200 });
  const s2 = createClockState();
  clockInput(s2, carry, 'press');
  clockInput(s2, carry, 'drag', { dx: 0, dy: -40 });
  clockInput(s2, carry, 'release', { vx: 0, vy: -0.5 });
  assert.ok(s2.carry > 0, 'thrown upwards, forwards');
  run(s2, carry, 2000);
  assert.ok(s2.target > 0.5, `carried well past where it was let go: ${s2.target}`);
  assert.equal(s2.carry, 0, 'and it came to rest');

  const s3 = createClockState();
  clockInput(s3, carry, 'press', {}, { reducedMotion: true });
  clockInput(s3, carry, 'drag', { dx: 0, dy: -40 }, { reducedMotion: true });
  clockInput(s3, carry, 'release', { vx: 0, vy: -0.5 }, { reducedMotion: true });
  assert.equal(s3.carry, 0, 'with reduced motion nothing carries on');
  assert.equal(s3.shown, 0.2, 'and the scene is exactly where the hand left it');
});

test('smooth follows a little behind and settles; spring overshoots a touch and settles', () => {
  const smooth = clock({ source: 'wheel', follow: 'smooth', span: 4 });
  const s = createClockState();
  clockInput(s, smooth, 'wheel', { notches: 2 });
  assert.equal(s.target, 0.5);
  assert.equal(s.shown, 0, 'not at once');
  clockStep(s, smooth, 16);
  assert.ok(s.shown > 0 && s.shown < 0.5, `on its way: ${s.shown}`);
  const frames = run(s, smooth, 3000);
  assert.ok(frames < 100, `it stops asking for frames: ${frames}`);
  assert.equal(s.shown, 0.5);

  const spring = clock({ source: 'wheel', follow: 'spring', span: 4 });
  const p = createClockState();
  clockInput(p, spring, 'wheel', { notches: 4 });
  let most = 0;
  for (let t = 0; t < 2000; t += 16) { clockStep(p, spring, 16); most = Math.max(most, p.shown); }
  assert.ok(most > 1 && most < 1.15, `a small overshoot: ${most}`);
  assert.equal(p.shown, 1);

  const reduced = createClockState();
  clockInput(reduced, spring, 'wheel', { notches: 2 }, { reducedMotion: true });
  assert.equal(reduced.shown, 0.5, 'with reduced motion it follows exactly');
});

// Fluidly: a hand travelling through a scene, a notch or a flick at a time. Smoothly eased into each
// notch, fast then slow, so a steady hand moved the Deep Zoom's dive in surges (sceneClock.js).
test('fluidly, a steady hand moves the scene at a steady speed, and it rests where the hand left it', () => {
  const speedsUnder = (follow) => {
    const c = clock({ source: 'wheel', follow, span: 48 });
    const s = createClockState();
    const speeds = [];
    let last = 0;
    let most = 0;
    for (let t = 0; t <= 3200; t += 16) {
      if (t % 208 === 0 && t < 2080) clockInput(s, c, 'wheel', { notches: 1 });
      clockStep(s, c, 16);
      if (t > 800 && t < 2080) speeds.push(s.shown - last);
      last = s.shown;
      most = Math.max(most, s.shown);
    }
    return { ratio: Math.max(...speeds) / Math.min(...speeds), s, most };
  };
  const smooth = speedsUnder('smooth');
  const fluid = speedsUnder('fluid');
  assert.ok(smooth.ratio > 5, `smoothly, it surges and brakes at every notch: ${smooth.ratio}`);
  assert.ok(fluid.ratio < 1.35, `fluidly, nearly steady: ${fluid.ratio}`);
  assert.equal(fluid.s.shown, 10 / 48, 'at rest where ten notches put it');
  assert.ok(fluid.most <= 10 / 48 + 1e-9, 'never past it');
  assert.equal(cleanClock({ source: 'wheel', controlId: 'w', follow: 'fluid' }).follow, 'fluid');

  const reduced = createClockState();
  clockInput(reduced, clock({ source: 'wheel', follow: 'fluid', span: 4 }), 'wheel', { notches: 2 }, { reducedMotion: true });
  assert.equal(reduced.shown, 0.5, 'with reduced motion it follows exactly');
});

test('fluidly, a throw carries on longer and adds to what still moves; holding the drag brakes it', () => {
  const throwOnce = (follow) => {
    const c = clock({ release: 'carry', span: 1000, follow });
    const s = createClockState();
    clockInput(s, c, 'press');
    clockInput(s, c, 'release', { vx: 0, vy: -0.5 });
    run(s, c, 4000);
    return s.target;
  };
  assert.ok(throwOnce('fluid') > throwOnce('smooth') * 2, `${throwOnce('fluid')} against ${throwOnce('smooth')}`);

  const c = clock({ release: 'carry', span: 1000, follow: 'fluid' });
  const s = createClockState();
  clockInput(s, c, 'press');
  clockInput(s, c, 'release', { vx: 0, vy: -0.5 });
  run(s, c, 400);
  const moving = s.carry;
  clockInput(s, c, 'press');
  assert.equal(s.carry, moving, 'a hand on it does not stop it dead');
  run(s, c, 96);
  clockInput(s, c, 'release', { vx: 0, vy: -0.5 });
  assert.ok(s.carry > 0.5 / 1000, `flicked again, faster than the flick alone: ${s.carry}`);

  clockInput(s, c, 'press');
  run(s, c, 1500);
  clockInput(s, c, 'release', { vx: 0, vy: 0 });
  assert.ok(s.carry < 0.5 / 1000 * 0.01, `held still, it braked, and let go it stays: ${s.carry}`);

  const smooth = clock({ release: 'carry', span: 1000, follow: 'smooth' });
  const t = createClockState();
  clockInput(t, smooth, 'press');
  clockInput(t, smooth, 'release', { vx: 0, vy: -0.5 });
  run(t, smooth, 100);
  clockInput(t, smooth, 'press');
  assert.equal(t.carry, 0, 'smoothly, a hand on it stops it, as before');
});

test('a value clock starts where the value is; the pointer drives one across or down', () => {
  const value = clock({ source: 'value', follow: 'smooth' });
  const v = createClockState();
  clockInput(v, value, 'value', { normalized: 0.7 });
  assert.equal(v.shown, 0.7, 'the first look is where it starts, not something to glide up to');
  clockInput(v, value, 'value', { normalized: 0.2 });
  assert.equal(v.target, 0.2);
  assert.equal(v.shown, 0.7, 'later changes are followed');
  assert.equal(clockInput(v, value, 'wheel', { notches: 1 }), false, 'a value clock hears only the value');

  const across = clock({ source: 'pointerX' });
  const a = createClockState();
  clockInput(a, across, 'pointer', { x: 0.25, y: 0.9, inside: true });
  assert.equal(a.shown, 0.25);
  assert.equal(clockInput(a, across, 'pointer', { inside: false }), false, 'left: it stays where it was');
  assert.equal(a.shown, 0.25);
  const down = clock({ source: 'pointerY', release: 'back' });
  const d = createClockState();
  clockInput(d, down, 'pointer', { x: 0.25, y: 0.9, inside: true });
  assert.equal(d.shown, 0.9);
  clockInput(d, down, 'pointer', { inside: false });
  assert.equal(d.shown, 0, 'back: it goes home when the pointer leaves');
});

/** Frames that come only when told: `tick(ms)` runs one at that much later. */
function fakeFrames() {
  let now = 0;
  let pending = null;
  return {
    request: (fn) => { pending = fn; return 1; },
    cancel: () => { pending = null; },
    now: () => now,
    tick(ms = 16) { now += ms; const fn = pending; pending = null; fn?.(now); return !!fn; },
    get waiting() { return !!pending; },
  };
}

const driven = (id, c, over = {}) => ({ id, name: id, trigger: { type: 'open' }, length: 1000, loop: false, clips: [], clock: cleanClock(c), ...over });

test('the runtime: a driven scene is always on show, posed where its clock is, and no trigger plays it', () => {
  const frames = fakeFrames();
  let changes = 0;
  const runtime = createSceneRuntime({ frames, onChange: () => { changes += 1; } });
  const fader = driven('f', { source: 'drag', controlId: 'pad', follow: 'smooth', span: 100 });
  runtime.setScenes([fader]);
  assert.equal(sceneWaitsFor(fader, { type: 'open' }), false);
  runtime.open();
  assert.deepEqual(runtime.plays().map((p) => [p.scene.id, p.phase, p.at]), [['f', 'a', 0]], 'at its start, posed');
  assert.equal(runtime.plays()[0].driven, true, 'and marked as driven: a value clip holds its end there (valueDrawn.js)');
  assert.equal(runtime.start('f'), false, 'a driven scene is not played by time');

  assert.deepEqual(runtime.input('other', 'press'), []);
  runtime.input('pad', 'press');
  const moved = runtime.input('pad', 'drag', { dx: 0, dy: -50 });
  assert.deepEqual(moved, ['f']);
  assert.ok(frames.waiting, 'a frame is asked for while it catches up');
  while (frames.tick()) { /* until it settles */ }
  assert.equal(runtime.plays()[0].at, 500, 'half way through the scene');
  assert.equal(frames.waiting, false, 'and once settled, no more frames');
  assert.ok(changes > 2);

  assert.equal(runtime.seek('f', 0.25), true, 'a script can still put it somewhere');
  assert.equal(runtime.plays()[0].at, 250);

  runtime.setScenes([]);
  assert.deepEqual(runtime.plays(), []);
  runtime.setScenes([fader]);
  assert.equal(runtime.plays()[0].at, 0, 'taken out and put back, it starts again from its start');
  runtime.destroy();
});

test('a move of the hand is drawn once, by the frame it wakes, not also as it comes', () => {
  // Each publish redraws every control on the scene; a drag on the Night Drive's road (Showpieces)
  // ran at half the frame rate while each move was published twice.
  const frames = fakeFrames();
  let changes = 0;
  const runtime = createSceneRuntime({ frames, onChange: () => { changes += 1; } });
  runtime.setScenes([driven('f', { source: 'drag', controlId: 'pad', follow: 'exact', span: 100 })]);
  runtime.input('pad', 'press');
  const before = changes;
  assert.deepEqual(runtime.input('pad', 'drag', { dx: 0, dy: -30 }), ['f']);
  assert.equal(changes, before, 'nothing published as the move comes');
  assert.equal(runtime.plays()[0].at, 300, 'though the runtime already knows where the scene is');
  assert.ok(frames.tick());
  assert.equal(changes, before + 1, 'the frame publishes it');
  runtime.input('pad', 'drag', { dx: 0, dy: -40 });
  runtime.input('pad', 'drag', { dx: 0, dy: -50 });
  while (frames.tick()) { /* until it settles */ }
  assert.equal(changes, before + 2, 'two moves in one frame: drawn once');
  assert.equal(runtime.plays()[0].at, 500);
  runtime.destroy();
});

test('the runtime lists which controls each kind of input is wanted from', () => {
  const listeners = sceneListeners([
    driven('a', { source: 'value', controlId: 'k1' }),
    driven('b', { source: 'pointerX', controlId: 'k2' }),
    driven('c', { source: 'pointerY', controlId: 'k3' }),
    driven('d', { source: 'drag', controlId: 'k4' }),
    driven('e', { source: 'wheel', controlId: 'k5' }),
    { id: 's', trigger: { type: 'state', controlId: 'k6', to: 'hover' }, clips: [] },
  ]);
  assert.deepEqual([...listeners.value], ['k1']);
  assert.deepEqual([...listeners.pointer].sort(), ['k2', 'k3']);
  assert.deepEqual([...listeners.drag], ['k4']);
  assert.deepEqual([...listeners.wheel], ['k5']);
  assert.deepEqual([...listeners.state], ['k6']);
});

// --- A clock heard on one part of the control ------------------------------------------------------

import { partRectOf, pointInRect, pointerInRect } from '../src/CE_Application/utils/sceneClock.js';
import { clockParts } from '../src/CE_Application/utils/sceneRuntime.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

test('a clock may name a part of its control; a value clock may not, the value being the control\'s', () => {
  assert.equal(cleanClock({ source: 'drag', controlId: 'b', part: 'key' }).part, 'key');
  assert.equal('part' in cleanClock({ source: 'drag', controlId: 'b' }), false, 'the whole control: nothing stored');
  assert.equal('part' in cleanClock({ source: 'value', controlId: 'b', part: 'key' }), false);
  assert.equal('part' in cleanClock({ source: 'drag', controlId: 'b', part: 'no spaces' }), false);
});

test('a part\'s area comes from its layout and the control\'s size; a point is over it or not', () => {
  const button = createControl('Button');
  Object.assign(button._children.Transform, { width: 200, height: 120 });
  const key = partRectOf(button, 'key');
  assert.deepEqual(key, { x: 20, y: 12, width: 160, height: 96 });
  assert.equal(partRectOf(button, 'nothing'), null);
  assert.equal(pointInRect({ x: 100, y: 60 }, key), true);
  assert.equal(pointInRect({ x: 5, y: 5 }, key), false, 'in the button, outside its key');
  assert.deepEqual(pointerInRect({ x: 100, y: 60 }, key), { x: 0.5, y: 0.5, inside: true });
});

test('the runtime gives an input on a part to the clocks on that part, and the rest to the whole control\'s', () => {
  const frames = fakeFrames();
  const runtime = createSceneRuntime({ frames });
  const onKey = driven('k', { source: 'drag', controlId: 'b', part: 'key', follow: 'exact', span: 100 });
  const whole = driven('w', { source: 'drag', controlId: 'b', follow: 'exact', span: 100 });
  runtime.setScenes([onKey, whole]);
  assert.deepEqual([...clockParts([onKey, whole], 'drag', 'b')].sort(), ['', 'key']);
  runtime.input('b', 'press', {});
  runtime.input('b', 'drag', { dx: 0, dy: -50 });
  assert.deepEqual(runtime.plays().map((p) => [p.scene.id, p.at]), [['k', 0], ['w', 500]], 'a drag off the key moves only the whole control\'s');
  runtime.input('b', 'press', { part: 'key' });
  runtime.input('b', 'drag', { dx: 0, dy: -30, part: 'key' });
  assert.equal(runtime.plays().find((p) => p.scene.id === 'k').at, 300, 'and one on the key moves the key\'s');
  runtime.destroy();
});

test('a scene the hand drives keeps the length it was given and cuts a clip past its end; one that plays by itself grows, and says so', async () => {
  const { cleanScene, sceneFits } = await import('../src/CE_Application/utils/sceneFormat.js');
  const clip = (id, start, length) => ({ id, controlId: 'k', target: 'Transform', start, length, effect: { kind: 'keyframes', frames: [{ at: 0, opacity: 0 }, { at: 1, opacity: 1 }] } });
  const driven = { id: 's', name: 'Dive', trigger: { type: 'script' }, length: 1000, clips: [clip('a', 0, 1000), clip('b', 900, 300), clip('c', 1500, 200)],
    clock: { source: 'value', controlId: 'k', follow: 'exact' } };
  const read = cleanScene(driven);
  assert.equal(read.length, 1000, 'not 1,200: the knob at its top poses the scene\'s end, not 200 ms past it');
  assert.deepEqual(read.clips.map((c) => [c.id, c.start, c.length]), [['a', 0, 1000], ['b', 900, 100], ['c', 990, 10]]);
  assert.deepEqual(sceneFits(driven), { stretched: 0, cut: ['b', 'c'] });
  const timed = { ...driven, clock: undefined };
  assert.equal(cleanScene(timed).length, 1700, 'a scene that plays by itself still runs to its last clip');
  assert.deepEqual(sceneFits(timed), { stretched: 1700, cut: [] });
  assert.deepEqual(sceneFits({ ...driven, clips: [clip('a', 0, 1000)] }), { stretched: 0, cut: [] }, 'nothing to say');
  assert.deepEqual(cleanScene(read), read, 'read again, the same');
});

test('a spring settles however slowly the page draws: a long frame is taken in short steps', () => {
  // Stepped once a 64 ms frame (the longest clockStep takes), it diverged: past 10^4 within 3 s.
  const spring = clock({ source: 'wheel', follow: 'spring', span: 4 });
  for (const frame of [16, 33, 50, 64, 100]) {
    const p = createClockState();
    clockInput(p, spring, 'wheel', { notches: 3 });
    let most = 0;
    for (let t = 0; t < 3000; t += frame) { clockStep(p, spring, frame); most = Math.max(most, Math.abs(p.shown - 0.75)); }
    assert.ok(most <= 0.75 + 1e-9, `${frame} ms frames: never further from 0.75 than it started (${most})`);
    assert.equal(p.shown, 0.75, `${frame} ms frames: settled`);
  }
});
