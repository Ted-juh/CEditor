// animationFollowUps.test.js — what an animation does when it is set off again while it still plays
// (`again`), and when the state that holds it ends (`release`): utils/animationFollowUps.js, played by
// the CSS keyframe player (utils/keyframeAnimation.js) and the sequence player (utils/keyframePlayer.js),
// with the pose a run has reached worked out by utils/keyframePose.js.
//
// The rough edges these answer, found 2026-12-02: a loop while hovered snapped off mid-cycle when the
// pointer left; a pop clicked again jumped back to its first frame; a sequence's pose vanished in one
// step when its state ended; a value change that came while its animation played got none. Unset,
// each still does what it did, which the first tests here hold.
import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';
import * as anime from 'animejs';

import {
  AGAIN_CHOICES, RELEASE_CHOICES, againChoices, defaultAgain, readAgain, readRelease, readReleaseMs, releaseChoices, releaseLabel,
} from '../src/CE_Application/utils/animationFollowUps.js';
import { carriedFrames, framePoseAt, glideFrames, runPoseAt } from '../src/CE_Application/utils/keyframePose.js';
import { createKeyframePlayer, readKeyframes } from '../src/CE_Application/utils/keyframeAnimation.js';
import { describeAnimation } from '../src/CE_Application/utils/animationModel.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { resolveInteractiveControl } from '../src/CE_Application/utils/interactionRuntime.js';
import { disposeKeyframePlayer, keyframePlayerFor, syncKeyframePlayer, useAnime, useFrames } from '../src/CE_Application/utils/keyframePlayer.js';
import { cleanScene } from '../src/CE_Application/utils/sceneFormat.js';
import { keyframeOverlays } from '../src/CE_Application/stores/keyframeOverlays.js';

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// --- The settings ---------------------------------------------------------------------------------

test('unset, each is what the runtime always did: a value change lets the run finish, anything else starts over, a state ending stops it', () => {
  assert.equal(defaultAgain('valueChange'), 'finish');
  for (const type of ['event', 'script', 'stateChange', 'valueStep', 'beat', 'clip', 'noteOn']) assert.equal(defaultAgain(type), 'restart', type);
  assert.equal(readAgain({ trigger: { type: 'valueChange' } }), 'finish');
  assert.equal(readAgain({ trigger: { type: 'event' } }), 'restart');
  assert.equal(readAgain({ trigger: { type: 'event' }, again: 'nonsense' }), 'restart', 'a word it does not know is its default');
  assert.equal(readAgain({ trigger: { type: 'valueChange' }, again: 'queue' }), 'queue');
  assert.equal(readRelease({}), 'stop');
  assert.equal(readRelease({ release: 'glide' }), 'glide');
  assert.equal(readReleaseMs({}), 150);
  assert.equal(readReleaseMs({ releaseMs: 5 }), 20, 'clamped');
  assert.equal(readReleaseMs({ releaseMs: 400 }, { timeScale: 2 }), 800, 'slowed with the rest of the panel');
});

test('each question is asked only of an animation it applies to', () => {
  const row = (animation) => describeAnimation('a', animation);
  const oneShot = row({ kind: 'keyframes', trigger: { type: 'event', event: 'click' }, frames: [{ at: 0, scale: 1 }] });
  assert.deepEqual(againChoices(oneShot), [...AGAIN_CHOICES]);
  assert.deepEqual(releaseChoices(oneShot), [], 'a one-shot has no state to end');
  const loop = row({ kind: 'keyframes', iterations: 'infinite', trigger: { type: 'stateChange', to: ['hover'] }, frames: [{ at: 0, scale: 1 }] });
  assert.deepEqual(againChoices(loop), [], 'a loop while in a state is not set off again');
  assert.deepEqual(releaseChoices(loop), ['stop', 'round', 'glide']);
  const staggered = row({ kind: 'keyframes', optionStagger: 40, iterations: 'infinite', trigger: { type: 'stateChange', to: ['hover'] }, frames: [{ at: 0, scale: 1 }] });
  assert.deepEqual(releaseChoices(staggered), ['stop', 'round'], 'options each somewhere else in it: no one pose to glide from');
  for (const type of ['always', 'hold']) {
    assert.deepEqual(againChoices(row({ kind: 'keyframes', trigger: { type }, frames: [{ at: 0, scale: 1 }] })), [], type);
  }
  const sequence = row({ kind: 'sequence', trigger: { type: 'stateChange', to: ['hover'] } });
  assert.deepEqual(againChoices(sequence), [...AGAIN_CHOICES]);
  assert.deepEqual(releaseChoices(sequence), [...RELEASE_CHOICES]);
  assert.equal(releaseLabel('round', sequence), 'Play to the end');
  assert.equal(releaseLabel('round', row({ kind: 'sequence', loop: true, trigger: { type: 'stateChange', to: ['hover'] } })), 'Finish the round');
  assert.deepEqual(releaseChoices(row({ kind: 'sequence', trigger: { type: 'stateChange', to: ['*'] } })), [], 'on any change: no state to end');
  assert.deepEqual(againChoices(row({ kind: 'sequence', trigger: { type: 'valueChange' } })), [], 'one that follows the value is not set off');
  assert.deepEqual(againChoices(row({ kind: 'transition' })), [], 'a transition already carries on from where it is');
  assert.deepEqual(releaseChoices(row({ kind: 'transition' })), []);
  // The tab reads each as the players do.
  assert.equal(row({ kind: 'keyframes', trigger: { type: 'valueChange' } }).again, 'finish');
  assert.equal(row({ kind: 'keyframes', release: 'round' }).release, 'round');
});

// --- The pose a run has reached ------------------------------------------------------------------

test('a pose is drawn as CSS draws it: between the frames that set each property, each stretch eased on its own', () => {
  const frames = [{ at: 0, scale: 1, opacity: 1 }, { at: 0.5, scale: 2 }, { at: 1, scale: 1, opacity: 0 }];
  assert.deepEqual(framePoseAt(frames, 0.25, 'linear'), { scale: 1.5, opacity: 0.75 }, 'opacity passes through the frame that leaves it out');
  // Eased per stretch: a quarter of the way is half way through the first stretch, where `ease-in` lags.
  const lagging = framePoseAt(frames, 0.25, 'cubic-bezier(0.42, 0, 1, 1)');
  assert.ok(lagging.scale < 1.5 && lagging.scale > 1, `eased inside the stretch: ${lagging.scale}`);
  // A property set only in the middle runs to and from the element's own value.
  assert.deepEqual(framePoseAt([{ at: 0.5, rotate: 90 }], 0.25, 'linear'), { rotate: 45 });
  // An offset is drawn with both axes, the one left out at 0.
  assert.deepEqual(framePoseAt([{ at: 0, x: 0 }, { at: 1, y: 10 }], 0.5, 'linear'), { x: 0, y: 5 });
  // A colour between two frames is known; between a frame and the element's own colour it is not.
  assert.deepEqual(framePoseAt([{ at: 0, fill: 'FF000000' }, { at: 1, fill: 'FFFFFFFF' }], 0.5, 'linear'), { fill: 'FF808080' });
  assert.deepEqual(framePoseAt([{ at: 0.5, fill: 'FFFF0000' }], 0.25, 'linear'), {});
});

test('where a run has got to: its delay, its iterations, the way back of one that alternates, and past its end', () => {
  const entry = { frames: [{ at: 0, scale: 1 }, { at: 1, scale: 2 }], duration: 100, delay: 50, iterations: 3, direction: 'alternate', easing: 'linear' };
  assert.equal(runPoseAt(entry, 20), null, 'still in its delay');
  assert.deepEqual(runPoseAt(entry, 75).pose, { scale: 1.25 });
  assert.deepEqual(runPoseAt(entry, 175).pose, { scale: 1.75 }, 'the second iteration goes back');
  assert.equal(runPoseAt(entry, 175).iteration, 1);
  assert.equal(runPoseAt(entry, 400), null, 'over');
  assert.deepEqual(runPoseAt({ ...entry, direction: 'alternate-reverse' }, 75).pose, { scale: 1.75 }, 'alternate-reverse starts backwards');
  assert.ok(runPoseAt({ ...entry, iterations: 'infinite' }, 100000), 'a loop never ends');
  assert.deepEqual(carriedFrames([{ at: 0, scale: 1 }, { at: 0.5, scale: 1.2 }, { at: 1, scale: 1 }], { scale: 1.1 }),
    [{ at: 0, scale: 1.1 }, { at: 0.5, scale: 1.2 }, { at: 1, scale: 1 }]);
  assert.deepEqual(glideFrames({ opacity: 0.8 }), [{ at: 0, opacity: 0.8 }, { at: 1 }], 'nothing at the end: each property runs to its own');
});

// --- The CSS keyframe player ---------------------------------------------------------------------

function knobWith(animations) {
  const knob = createControl('Knob');
  knob._children.Animations.enabled = true;
  Object.assign(knob._children.Animations._children, animations);
  return knob;
}
const POP_FRAMES = [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.2 }, { at: 1, scale: 1 }];
const pop = (extra = {}) => ({
  _type: 'Animation', name: 'pop', enabled: true, kind: 'keyframes', duration: 400, delay: 0, easing: 'linear', iterations: 1,
  trigger: { type: 'event', event: 'click' }, targets: [{ path: 'Transform' }], frames: POP_FRAMES, ...extra,
});
const glow = (extra = {}) => ({
  _type: 'Animation', name: 'glow', enabled: true, kind: 'keyframes', duration: 800, delay: 0, easing: 'linear', iterations: 'infinite',
  direction: 'alternate', trigger: { type: 'stateChange', to: ['hover'], from: ['*'] }, targets: [{ path: 'Transform' }],
  frames: [{ at: 0, opacity: 1 }, { at: 1, opacity: 0.6 }], ...extra,
});

/** A player on a fake clock: `at(ms, session, plays)` draws one frame and says what plays. */
function cssPlayer(control) {
  let clock = 0;
  const player = createKeyframePlayer({ now: () => clock });
  return (ms, session = {}, plays = {}) => {
    clock = ms;
    const out = player.next(resolveInteractiveControl(control, { animationsEnabled: true, ...session }).runtime, { plays });
    return { ...out, css: [...out.parts.values()].flat() };
  };
}

test('a click while a pop plays: started over, by default; let finish; carried on from its pose; played once more at its end', () => {
  const restart = cssPlayer(knobWith({ pop: pop() }));
  restart(0);
  const first = restart(100, {}, { pop: 1 }).css[0];
  const again = restart(200, {}, { pop: 2 });
  assert.deepEqual(again.fired, ['pop']);
  assert.notEqual(again.css[0], first, 'the other phase: the browser starts it over');

  const finish = cssPlayer(knobWith({ pop: pop({ again: 'finish' }) }));
  finish(0);
  const going = finish(100, {}, { pop: 1 }).css;
  const ignored = finish(200, {}, { pop: 2 });
  assert.deepEqual(ignored.fired, []);
  assert.deepEqual(ignored.css, going, 'untouched');
  assert.deepEqual(finish(600, {}, { pop: 3 }).fired, ['pop'], 'over, it plays again');

  const carry = cssPlayer(knobWith({ pop: pop({ again: 'carry' }) }));
  carry(0);
  carry(100, {}, { pop: 1 });
  const carried = carry(200, {}, { pop: 2 });
  assert.deepEqual(carried.fired, ['pop']);
  // 100 ms into 400 on the way from 1 to 1.2: 1.1, and on from there.
  assert.match(carried.rules, /@keyframes ce-kf-[a-z0-9]+-b\{0%\{scale:1\.1\}50%\{scale:1\.2\}100%\{scale:1\}\}/);

  const queue = cssPlayer(knobWith({ pop: pop({ again: 'queue' }) }));
  queue(0);
  queue(100, {}, { pop: 1 });
  const waiting = queue(200, {}, { pop: 2 });
  assert.deepEqual(waiting.fired, []);
  assert.equal(waiting.wakeAt, 500, 'the player asks to be woken when the run ends');
  assert.equal(queue(300, {}, { pop: 3 }).wakeAt, 500, 'remembered once, however often it comes');
  const once = queue(500, {}, { pop: 3 });
  assert.deepEqual(once.fired, ['pop'], 'and plays it then');
  assert.equal(once.wakeAt, null);
  assert.notEqual(once.css[0], waiting.css[0], 'from the top, in the other phase');
  assert.deepEqual(queue(950, {}, { pop: 3 }).fired, [], 'once more, not twice');
});

test('a play request (a script, the stage) starts it over as it always did, unless the animation says otherwise', () => {
  const nudge = (extra = {}) => ({ _type: 'Animation', name: 'nudge', enabled: true, kind: 'keyframes', duration: 300, delay: 0, easing: 'linear',
    iterations: 1, trigger: { type: 'valueChange', source: 'value.normalized', origin: 'any' }, targets: [{ path: 'Transform' }],
    frames: [{ at: 0, y: 0 }, { at: 1, y: -3 }], ...extra });
  const unset = cssPlayer(knobWith({ nudge: nudge() }));
  unset(0);
  assert.deepEqual(unset(100, {}, { nudge: 1 }).fired, ['nudge']);
  assert.deepEqual(unset(150, {}, { nudge: 2 }).fired, ['nudge'], 'unset: a request still starts it over, though a value change would let it finish');
  const told = cssPlayer(knobWith({ nudge: nudge({ again: 'finish' }) }));
  told(0);
  told(100, {}, { nudge: 1 });
  assert.deepEqual(told(150, {}, { nudge: 2 }).fired, [], 'told to let it finish: so does a request');
});

test('carried on with more than one iteration: from the pose, then the rest of its count, the way it would have gone', () => {
  const at = cssPlayer(knobWith({ pop: pop({ again: 'carry', iterations: 3, direction: 'alternate' }) }));
  at(0);
  at(100, {}, { pop: 1 });
  const carried = at(200, {}, { pop: 2 }).css;
  assert.equal(carried.length, 2);
  assert.match(carried[0], / 400ms linear 0ms 1 normal none$/);
  assert.match(carried[1], / 400ms linear 400ms 2 alternate-reverse none$/);
});

test('a value change while its animation plays still lets it finish unless told otherwise, and never during a drag', () => {
  const nudge = (extra = {}) => ({ _type: 'Animation', name: 'nudge', enabled: true, kind: 'keyframes', duration: 300, delay: 0, easing: 'linear',
    iterations: 1, trigger: { type: 'valueChange', source: 'value.normalized', origin: 'any' }, targets: [{ path: 'Transform' }],
    frames: [{ at: 0, y: 0 }, { at: 0.5, y: -3 }, { at: 1, y: 0 }], ...extra });
  const value = (v, more = {}) => ({ valueOverrideEnabled: true, valueOverride: v, ...more });
  const kept = cssPlayer(knobWith({ nudge: nudge() }));
  kept(0, value(0.5));
  assert.deepEqual(kept(100, value(0.6)).fired, ['nudge']);
  assert.deepEqual(kept(150, value(0.7)).fired, [], 'busy: as it always was');
  assert.deepEqual(kept(500, value(0.8)).fired, ['nudge']);

  const queued = cssPlayer(knobWith({ nudge: nudge({ again: 'queue' }) }));
  queued(0, value(0.5));
  queued(100, value(0.6));
  assert.equal(queued(150, value(0.7)).wakeAt, 400, 'the last turn is answered when the run ends');
  assert.deepEqual(queued(400, value(0.7)).fired, ['nudge']);

  const dragged = cssPlayer(knobWith({ nudge: nudge({ again: 'restart' }) }));
  dragged(0, value(0.5));
  assert.deepEqual(dragged(100, value(0.6, { dragging: true, pressed: true })).fired, [], 'never during a drag, whatever its again');
});

test('a loop whose state ends: stops at once by default; finishes the round it is in; glides back from where it is', () => {
  const stop = cssPlayer(knobWith({ glow: glow() }));
  stop(0);
  assert.equal(stop(100, { hover: true }).css.length, 1);
  assert.deepEqual(stop(1300, { hover: false }).css, [], 'gone that frame, as it always was');

  const round = cssPlayer(knobWith({ glow: glow({ release: 'round' }) }));
  round(0);
  const looping = round(100, { hover: true }).css[0];
  assert.match(looping, / infinite alternate none$/);
  // 1200 ms in: the second round, on its way back. Back and forth is the pair, so it plays out the two.
  const finishing = round(1300, { hover: false }).css[0];
  assert.equal(finishing, looping.replace(' infinite ', ' 2 '), 'the same animation, by name: the browser goes on with it, now counting to 2');
  assert.equal(round(1600, { hover: false }).css[0], finishing);
  assert.deepEqual(round(1800, { hover: false }).css, [], 'over at 1700');
  // Back before its round was over, it never stopped: the same animation, looping again.
  const again = cssPlayer(knobWith({ glow: glow({ release: 'round' }) }));
  again(0);
  const first = again(100, { hover: true }).css[0];
  again(1300, { hover: false });
  const back = again(1500, { hover: true });
  assert.equal(back.css[0], first, 'carries on, not started over');
  assert.deepEqual(back.fired, []);

  const glide = cssPlayer(knobWith({ glow: glow({ release: 'glide', releaseMs: 200 }) }));
  glide(0);
  glide(100, { hover: true });
  const gliding = glide(1300, { hover: false });
  // 1200 ms in, half way back from 0.6: 0.8, and from there to its own opacity.
  assert.match(gliding.rules, /@keyframes ce-kf-[a-z0-9]+-b\{0%\{opacity:0\.8\}100%\{\}\}/);
  assert.match(gliding.css[0], / 200ms cubic-bezier\(0\.25, 0\.46, 0\.45, 0\.94\) 0ms 1 normal none$/);
  assert.deepEqual(glide(1600, { hover: false }).css, [], 'over');
  assert.equal(glide(1700, { hover: true }).css[0], glide(1700, { hover: true }).css[0]);
  assert.match(glide(1700, { hover: true }).css[0], / infinite alternate none$/, 'back in the state, it loops again');
});

test('a step back carried on goes on the way the new step turns, mirrored', () => {
  const lean = { _type: 'Animation', name: 'lean', enabled: true, kind: 'keyframes', duration: 400, delay: 0, easing: 'linear', iterations: 1,
    again: 'carry', followTurn: true, trigger: { type: 'valueStep', steps: 4 }, targets: [{ path: 'Transform' }],
    frames: [{ at: 0, x: 0 }, { at: 0.5, x: 6 }, { at: 1, x: 0 }] };
  const at = cssPlayer(knobWith({ lean }));
  const value = (v) => ({ valueOverrideEnabled: true, valueOverride: v });
  at(0, value(0.5));
  at(100, value(0.75));                      // a step up: leaning right
  const back = at(200, value(0.5));          // a step back, 100 ms in, at x 3: on from there, to the left
  assert.match(back.rules, /\{0%\{translate:3px 0px\}50%\{translate:-6px 0px\}100%\{translate:0px 0px\}\}/);
});

test('an animation read for playing carries its answers', () => {
  const entry = readKeyframes({ kind: 'keyframes', again: 'carry', release: 'glide', releaseMs: 300, trigger: { type: 'event' }, frames: POP_FRAMES }, 'p', { timeScale: 2 });
  assert.equal(entry.again, 'carry');
  assert.equal(entry.release, 'glide');
  assert.equal(entry.releaseMs, 600);
});

// --- The sequence player -------------------------------------------------------------------------

const rotation = (keyframes) => ({ path: 'Parts.face.Layout.rotation', properties: ['transform'], keyframes });
const sequence = (extra = {}) => ({
  kind: 'sequence', enabled: true, duration: 1000, hold: true, loop: false,
  trigger: { type: 'stateChange', from: ['*'], to: ['hover'] },
  targets: [rotation([{ time: 0, value: 0 }, { time: 500, value: 90, easing: 'linear' }, { time: 1000, value: 0, easing: 'linear' }])],
  ...extra,
});
// A control whose face rests at 10°, so a glide back has somewhere of its own to go.
const sequenceControl = (animations) => ({
  _children: {
    Core: { id: 's' },
    Parts: { _children: { face: { _children: { Layout: { rotation: 10 } } } } },
    Animations: { _type: 'Animations', enabled: true, _children: animations },
  },
});

/** Releases on a clock of the test's own: `advance(ms)` runs the frames asked for. */
function fakeFrames() {
  let now = 0;
  let asked = [];
  useFrames({ request: (fn) => { asked.push(fn); return asked.length; }, cancel: () => {}, now: () => now });
  return (ms) => { now += ms; const due = asked; asked = []; for (const fn of due) fn(); };
}

/** Into the state, then the run held at `at` ms so a release starts from a known place. */
async function hoveredAt(id, control, at) {
  useAnime(anime);
  syncKeyframePlayer(id, control, { activeStates: [], valueNormalized: 0 });
  syncKeyframePlayer(id, control, { activeStates: ['hover'], valueNormalized: 0 });
  await sleep(20);
  const run = keyframePlayerFor(id).runs.get('turn');
  run.built.timeline.pause();
  run.built.timeline.seek(at, true);
  run.overlay = run.built.overlay();
  return run;
}
const rotationNow = (id) => get(keyframeOverlays)[id]?.['Parts.face.Layout.rotation'];

test('a sequence whose state ends: stops at once by default; plays backwards from where it is; plays on to its end', async () => {
  const advance = fakeFrames();
  try {
    await hoveredAt('s1', sequenceControl({ turn: sequence() }), 250);
    syncKeyframePlayer('s1', sequenceControl({ turn: sequence() }), { activeStates: [], valueNormalized: 0 });
    assert.equal(get(keyframeOverlays).s1, undefined, 'gone that frame, as it always was');
    disposeKeyframePlayer('s1');

    const back = sequenceControl({ turn: sequence({ release: 'reverse' }) });
    await hoveredAt('s2', back, 250);
    syncKeyframePlayer('s2', back, { activeStates: [], valueNormalized: 0 });
    assert.ok(Math.abs(rotationNow('s2') - 45) < 0.01, `from where it was: ${rotationNow('s2')}`);
    advance(125);
    assert.ok(Math.abs(rotationNow('s2') - 22.5) < 0.01, `back along its own track: ${rotationNow('s2')}`);
    advance(125);
    assert.equal(get(keyframeOverlays).s2, undefined, 'at its start, it lets go');
    disposeKeyframePlayer('s2');

    const on = sequenceControl({ turn: sequence({ release: 'round' }) });
    await hoveredAt('s3', on, 250);
    syncKeyframePlayer('s3', on, { activeStates: [], valueNormalized: 0 });
    advance(250);
    assert.ok(Math.abs(rotationNow('s3') - 90) < 0.01, `on to the end: ${rotationNow('s3')}`);
    advance(500);
    assert.equal(get(keyframeOverlays).s3, undefined, 'at the end it lets go, held or not');
    disposeKeyframePlayer('s3');
  } finally {
    useFrames(null);
  }
});

test('a sequence that glides back goes from where it is to the control\'s own value; back in its state, carried on, it starts from the glide', async () => {
  const advance = fakeFrames();
  try {
    const control = sequenceControl({ turn: sequence({ release: 'glide', releaseMs: 200, again: 'carry' }) });
    await hoveredAt('g', control, 250);
    syncKeyframePlayer('g', control, { activeStates: [], valueNormalized: 0 });
    assert.ok(Math.abs(rotationNow('g') - 45) < 0.01);
    advance(100);
    const mid = rotationNow('g');
    assert.ok(mid < 45 && mid > 10, `on its way to the face's own 10°: ${mid}`);
    // Back into hover mid-glide: carried on, the new run starts where the glide was.
    syncKeyframePlayer('g', control, { activeStates: ['hover'], valueNormalized: 0 });
    await sleep(20);
    const run = keyframePlayerFor('g').runs.get('turn');
    run.built.timeline.pause();
    run.built.timeline.seek(0, true);
    assert.ok(Math.abs(run.built.overlay()['Parts.face.Layout.rotation'] - mid) < 0.01, 'no jump back to 0');
    disposeKeyframePlayer('g');

    const plain = sequenceControl({ turn: sequence({ release: 'glide', releaseMs: 200 }) });
    await hoveredAt('h', plain, 250);
    syncKeyframePlayer('h', plain, { activeStates: [], valueNormalized: 0 });
    advance(200);
    assert.equal(get(keyframeOverlays).h, undefined, 'at rest, it lets go');
    disposeKeyframePlayer('h');
  } finally {
    useFrames(null);
  }
});

test('a sequence fired again while it plays: let finish, or once more at its end', async () => {
  useAnime(anime);
  const anyChange = (again) => sequenceControl({ turn: sequence({ again, duration: 160, hold: false, trigger: { type: 'stateChange', from: ['*'], to: ['*'] },
    targets: [rotation([{ time: 0, value: 0 }, { time: 160, value: 20, easing: 'linear' }])] }) });

  const finish = anyChange('finish');
  syncKeyframePlayer('f', finish, { activeStates: [], valueNormalized: 0 });
  syncKeyframePlayer('f', finish, { activeStates: ['hover'], valueNormalized: 0 });
  await sleep(20);
  const first = keyframePlayerFor('f').runs.get('turn');
  syncKeyframePlayer('f', finish, { activeStates: ['hover', 'pressed'], valueNormalized: 0 });
  assert.equal(keyframePlayerFor('f').runs.get('turn'), first, 'the run it had goes on');
  disposeKeyframePlayer('f');

  const queue = anyChange('queue');
  syncKeyframePlayer('q', queue, { activeStates: [], valueNormalized: 0 });
  syncKeyframePlayer('q', queue, { activeStates: ['hover'], valueNormalized: 0 });
  await sleep(20);
  const one = keyframePlayerFor('q').runs.get('turn');
  syncKeyframePlayer('q', queue, { activeStates: ['hover', 'pressed'], valueNormalized: 0 });
  assert.equal(keyframePlayerFor('q').runs.get('turn'), one);
  assert.equal(one.queued, true);
  // Node's clock for anime.js is a timer and runs slow: watch for the second run rather than guess when.
  let two = null;
  for (let waited = 0; waited < 1500 && !two; waited += 10) {
    await sleep(10);
    const now = keyframePlayerFor('q').runs.get('turn');
    if (now && now !== one) two = now;
  }
  assert.ok(two, 'played once more when the first ended');
  assert.equal(two.queued, false, 'once more, not twice');
  disposeKeyframePlayer('q');
});

// --- Text effects, a value's motion, words thrown --------------------------------------------------

test('a text effect, a value\'s motion and words thrown are asked what they can answer', () => {
  const row = (animation) => describeAnimation('a', animation);
  assert.deepEqual(againChoices(row({ kind: 'text', trigger: { type: 'event', event: 'click' } })), ['restart', 'finish', 'queue'], 'no one pose to carry on from');
  assert.deepEqual(againChoices(row({ kind: 'text', trigger: { type: 'textChange' } })), [], 'played as the words change, not as a run');
  assert.deepEqual(releaseChoices(row({ kind: 'text', iterations: 'infinite', trigger: { type: 'stateChange', to: ['hover'] } })), ['stop', 'round']);
  assert.deepEqual(againChoices(row({ kind: 'value', iterations: 1, trigger: { type: 'valueChange' } })), ['restart', 'finish', 'queue']);
  assert.deepEqual(releaseChoices(row({ kind: 'value', iterations: 'infinite', trigger: { type: 'stateChange', to: ['hover'] } })), ['stop', 'round']);
  assert.deepEqual(againChoices(row({ kind: 'emit', trigger: { type: 'stateChange', to: ['pressed'] } })), ['restart', 'finish', 'queue'], 'words are thrown once each time');
  assert.deepEqual(releaseChoices(row({ kind: 'emit', trigger: { type: 'stateChange', to: ['pressed'] } })), []);
});

test('words thrown while the last are in the air: thrown each time by default, held back, or once more as they land', () => {
  const plus = (again) => ({ _type: 'Animation', name: 'plus', enabled: true, kind: 'emit', shows: 'words', words: '+1', duration: 500, delay: 0,
    trigger: { type: 'event', event: 'click' }, ...(again ? { again } : {}) });
  const thrown = (again) => {
    const at = cssPlayer(knobWith({ plus: plus(again) }));
    at(0);
    at(100, {}, { plus: 1 });
    const second = at(200, {}, { plus: 2 });
    const landed = at(650, {}, { plus: 2 });
    return { second: second.emits.length, landed: landed.emits.length, wake: second.wakeAt };
  };
  assert.deepEqual(thrown(undefined), { second: 2, landed: 2, wake: null }, 'two in the air');
  assert.deepEqual(thrown('finish'), { second: 1, landed: 1, wake: null }, 'the second held back');
  // Once more: thrown when the first has flown its 500 ms, at 600.
  assert.deepEqual(thrown('queue'), { second: 1, landed: 2, wake: 600 });
});

test('a text effect and a value\'s motion that loop while hovered finish their round when the pointer leaves', () => {
  const label = createControl('Button');   // a button has a Hover state, and words of its own
  label._children.Animations = { _type: 'Animations', enabled: true, _children: {
    shine: { _type: 'Animation', name: 'shine', enabled: true, kind: 'text', effect: 'shimmer', way: 'in', duration: 600, stagger: 40,
      iterations: 'infinite', release: 'round', trigger: { type: 'stateChange', from: ['*'], to: ['hover'] }, targets: [{ path: 'Text' }] },
  } };
  const text = cssPlayer(label);
  text(0);
  const looping = text(100, { hover: true }).texts.get('')[0];
  assert.equal(looping.effect.iterations, 'infinite');
  const finishing = text(1000, { hover: false }).texts.get('')[0];
  assert.equal(finishing.phase, looping.phase, 'the same run: the browser goes on with each piece');
  assert.equal(finishing.effect.iterations, 2, '900 ms in: the second round');

  const knob = knobWith({ sway: { _type: 'Animation', name: 'sway', enabled: true, kind: 'value', duration: 400, delay: 0, iterations: 'infinite',
    release: 'round', trigger: { type: 'stateChange', from: ['*'], to: ['hover'] }, targets: [{ path: 'Value' }],
    frames: [{ at: 0 }, { at: 0.5, by: 0.1 }, { at: 1 }] } });
  const value = cssPlayer(knob);
  value(0);
  assert.equal(value(100, { hover: true }).values[0].iterations, 'infinite');
  const ending = value(1000, { hover: false });
  assert.equal(ending.values[0].iterations, 3, '900 ms in: the third round');
  assert.deepEqual(value(1400, { hover: false }).values, [], 'over at 1300');
});

// --- A colour the pose cannot say ----------------------------------------------------------------

test('a colour on its way to or from the element\'s own plays on as it was going, so it never jumps', () => {
  // The fill is red only in the middle: before and after, it runs to and from the control's own.
  const flash = pop({ again: 'carry', frames: [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.2, fill: 'FFFF0000' }, { at: 1, scale: 1 }] });
  const at = cssPlayer(knobWith({ pop: flash }));
  at(0);
  at(100, {}, { pop: 1 });
  const carried = at(200, {}, { pop: 2 });
  assert.match(carried.rules, /\{0%\{scale:1\.1\}50%\{scale:1\.2\}100%\{scale:1\}\}/, 'the scale carries on from its pose');
  const paint = carried.colours.get('').paint;
  assert.equal(paint.length, 1);
  assert.match(paint[0], / 400ms linear -100ms 1 normal none$/, 'the fill goes on from 100 ms into the run it was in');

  const glowing = glow({ release: 'glide', frames: [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6, fill: 'FFFF0000' }, { at: 1, opacity: 1 }] });
  const glide = cssPlayer(knobWith({ glow: glowing }));
  glide(0);
  glide(100, { hover: true });
  const left = glide(1400, { hover: false });
  // 1300 ms in: the second round, on its way back, between the red and the control's own; the fill
  // finishes the round, back at its own.
  assert.match(left.colours.get('').paint[0], / 800ms linear -1300ms 2 alternate none$/);
  assert.doesNotMatch(left.rules.split('\n').find((rule) => /\{0%\{opacity/.test(rule)) ?? '', /fill|background/, 'the glide itself leaves the fill alone');
});

// --- A sequence glides back to what the states still in force say -------------------------------

test('a sequence that glides back out of Pressed while still hovered lands on Hover\'s value', async () => {
  const advance = fakeFrames();
  try {
    const control = sequenceControl({ turn: sequence({ release: 'glide', releaseMs: 200, trigger: { type: 'stateChange', from: ['*'], to: ['pressed'] } }) });
    control._children.States = { _children: { Hover: { patches: { parts: { face: { 'Layout.rotation': 30 } } } } } };
    useAnime(anime);
    syncKeyframePlayer('p', control, { activeStates: ['hover'], valueNormalized: 0 });
    syncKeyframePlayer('p', control, { activeStates: ['hover', 'pressed'], valueNormalized: 0 });
    await sleep(20);
    const run = keyframePlayerFor('p').runs.get('turn');
    run.built.timeline.pause();
    run.built.timeline.seek(250, true);
    run.overlay = run.built.overlay();
    syncKeyframePlayer('p', control, { activeStates: ['hover'], valueNormalized: 0 });
    advance(195);
    assert.ok(Math.abs(rotationNow('p') - 30) < 1, `to Hover's 30°, not the face's own 10°: ${rotationNow('p')}`);
    disposeKeyframePlayer('p');
  } finally {
    useFrames(null);
  }
});

// --- Scenes ---------------------------------------------------------------------------------------

test('a scene keeps what its trigger does while it plays only when it is not the default, so an older scene reads as it did', () => {
  const raw = { id: 'pulse', name: 'Pulse', trigger: { type: 'event', controlId: 'pad', event: 'click' }, length: 1000, clips: [] };
  assert.equal(cleanScene({ ...raw, again: 'finish' }).again, 'finish');
  assert.equal(cleanScene({ ...raw, again: 'queue' }).again, 'queue');
  assert.equal('again' in cleanScene({ ...raw, again: 'restart' }), false, 'the default is not written');
  assert.equal('again' in cleanScene({ ...raw, again: 'carry' }), false, 'a scene has no pose to carry on from');
  assert.equal('again' in cleanScene(raw), false);
});

// --- Found by the exploratory run, 2026-12-02 -------------------------------------------------------

test('a round under way ends if the animation stops being drawn (reduced motion), and is not replayed when it is drawn again', () => {
  // The pointer left 1100 ms into the loop: finishing the pair, it ends at 1600. Reduced motion came on
  // at 1180 and went off at 1380; drawn again, the browser would start the same animation from its top
  // and play both rounds, long after the pointer had gone.
  const knob = knobWith({ glow: glow({ release: 'round' }) });
  let clock = 0;
  const player = createKeyframePlayer({ now: () => clock });
  const at = (ms, hover, reducedMotion = false) => {
    clock = ms;
    const out = player.next(resolveInteractiveControl(knob, { animationsEnabled: true, hover }).runtime, { reducedMotion });
    return [...out.parts.values()].flat();
  };
  at(0, false);
  at(100, true);
  assert.equal(at(1200, false).length, 1, 'finishing its round');
  assert.deepEqual(at(1280, false, true), [], 'reduced motion: nothing drawn');
  assert.deepEqual(at(1480, false), [], 'lifted before the round would have ended: still nothing, not the round again from its top');
  // A play waiting for its end is dropped the same way.
  const queued = cssPlayer(knobWith({ pop: pop({ again: 'queue' }) }));
  queued(0);
  queued(100, {}, { pop: 1 });
  assert.equal(queued(200, {}, { pop: 2 }).wakeAt, 500);
  assert.equal(queued(300, { animationsEnabled: false }, { pop: 2 }).wakeAt, null, 'switched off: the once-more is forgotten');
  assert.deepEqual(queued(600, {}, { pop: 2 }).fired, [], 'and not played when switched back on');
});
