// keyframeModel.test.js — the `sequence` kind: tracks, triggers, the anime.js timeline, the player.
// (It was called `keyframes` on the branch it was written on; the CSS kind kept that name.)
//
// anime.js runs in Node (its clock falls back from requestAnimationFrame), so the timeline the
// player plays is the one these tests seek, and the player itself is driven here with a real
// clock: a state change starts it, the overlay store fills, the state leaving empties it.
import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';
import * as anime from 'animejs';

import {
  KEYFRAME_DEFAULTS,
  keyframeAnimations,
  isColourTarget,
  argbToRgba,
  rgbaToArgb,
  normalizeKeyframes,
  keyframesDuration,
  addKeyframe,
  removeKeyframe,
  updateKeyframe,
  triggerFires,
  triggerHeld,
  easingFunction,
  buildKeyframeTimeline,
  sampleKeyframes,
  formatAxisLabel,
  axisScale,
  AXIS_FILL,
} from '../src/CE_Application/utils/keyframeModel.js';

test('the ruler fits the animation: its length ends nine tenths of the way across, on round ticks', () => {
  // The scale was fixed at 250 ms per 90 px, so a 120 ms sequence sat in the first 43 px of a
  // ruler that ran to two seconds. Pixels per ms is stepPx / stepVal.
  for (const [duration, width] of [[120, 880], [1000, 880], [1000, 300], [4000, 1200], [60000, 900], [10, 500]]) {
    const { stepVal, stepPx } = axisScale(duration, width);
    const endPx = duration * (stepPx / stepVal);
    assert.ok(Math.abs(endPx - width * AXIS_FILL) < 0.001, `${duration} ms on ${width} px ends at ${endPx}`);
    assert.ok(stepPx >= 90 - 0.001 && stepPx <= 250, `${duration} ms on ${width} px: a label every ${stepPx} px`);
    const mantissa = stepVal / 10 ** Math.floor(Math.log10(stepVal));
    assert.ok([1, 2, 2.5, 5].includes(Number(mantissa.toFixed(6))), `${stepVal} ms is not a round tick`);
  }
  assert.deepEqual(axisScale(1000, 1000), { stepVal: 100, stepPx: 90 });
  // Nonsense in, something drawable out.
  assert.ok(axisScale(0, 0).stepPx > 0);
  assert.ok(axisScale(NaN, -5).stepVal > 0);
});
import { syncKeyframePlayer, disposeKeyframePlayer, scrubKeyframes, clearKeyframeScrub, useAnime, keyframePlayerFor } from '../src/CE_Application/utils/keyframePlayer.js';
import { keyframeOverlays } from '../src/CE_Application/stores/keyframeOverlays.js';
import { EASING_BEZIERS } from '../src/CE_Application/utils/animationModel.js';

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

const rotation = (keyframes) => ({ path: 'Parts.face.Layout.rotation', properties: ['transform'], keyframes });
const colour = (keyframes) => ({ path: 'Parts.face.Background.Fill.colour', properties: ['background-color'], keyframes });

function sequence(overrides = {}) {
  return {
    kind: 'sequence',
    enabled: true,
    duration: 1000,
    hold: true,
    loop: false,
    trigger: { type: 'stateChange', from: ['*'], to: ['hover'] },
    targets: [
      rotation([{ time: 0, value: 0 }, { time: 500, value: 90, easing: 'linear' }, { time: 1000, value: 0, easing: 'outQuad' }]),
      colour([{ time: 200, value: 'FFFF0000' }, { time: 800, value: 'FF0000FF', easing: 'linear' }]),
      { path: 'Parts.face.opacity', properties: ['opacity'], keyframes: [{ time: 0, value: 0.5 }] },
    ],
    ...overrides,
  };
}

const controlWith = (animations) => ({ _children: { Core: { id: 'c' }, Animations: { _type: 'Animations', enabled: true, _children: animations } } });

// --- Values and tracks ------------------------------------------------------------------------

test('colours go to anime as rgba and come back as AARRGGBB', () => {
  assert.equal(argbToRgba('80FF8000'), 'rgba(255, 128, 0, 0.502)');
  assert.equal(argbToRgba('#00FF00'), 'rgba(0, 255, 0, 1)');
  assert.equal(argbToRgba('nonsense'), 'rgba(0, 0, 0, 0)');
  assert.equal(rgbaToArgb('rgba(255, 128, 0, 0.5)'), '80FF8000');
  assert.equal(rgbaToArgb('rgb(1, 2, 3)'), 'FF010203');
  assert.equal(rgbaToArgb('ff00ff00'), 'FF00FF00');
  assert.equal(rgbaToArgb('00ff00'), 'FF00FF00');
  assert.ok(isColourTarget(colour([])));
  assert.ok(!isColourTarget(rotation([])));
});

test('a track is cleaned and sorted, never in place', () => {
  const target = rotation([{ time: 700, value: '9' }, { time: -5, value: 'x', easing: 'nonsense' }, null, { time: 300.4, value: 2, easing: 'linear' }]);
  const frames = normalizeKeyframes(target);
  assert.deepEqual(frames, [
    { time: 0, value: 0, easing: KEYFRAME_DEFAULTS.easing },
    { time: 300, value: 2, easing: 'linear' },
    { time: 700, value: 9, easing: KEYFRAME_DEFAULTS.easing },
  ]);
  assert.equal(target.keyframes.length, 4, 'the stored array is untouched');
  assert.equal(keyframesDuration(sequence()), 1000);
  assert.equal(keyframesDuration(sequence({ duration: 300 })), 1000, 'the axis reaches the last keyframe');
  assert.equal(keyframesDuration({ targets: [] }), KEYFRAME_DEFAULTS.duration);
});

test('adding, moving and removing a keyframe keep the track sorted and say where it went', () => {
  let target = rotation([{ time: 0, value: 0 }, { time: 600, value: 1 }]);
  target = addKeyframe(target, { time: 300, value: 5, easing: 'inQuad' });
  assert.deepEqual(target.keyframes.map((k) => k.time), [0, 300, 600]);
  target = addKeyframe(target, { time: 300, value: 7 });
  assert.equal(target.keyframes[1].value, 7, 'one at the same time replaces');
  const moved = updateKeyframe(target, 1, { time: 900 });
  assert.deepEqual(moved.target.keyframes.map((k) => k.time), [0, 600, 900]);
  assert.equal(moved.index, 2, 'the selection can follow it');
  // One arrow key beside a neighbour used to delete the neighbour: a move onto a taken time is
  // refused, and the rest of the patch still lands.
  const onto = updateKeyframe(moved.target, 2, { time: 600, value: 3 });
  assert.deepEqual(onto.target.keyframes.map((k) => k.time), [0, 600, 900], 'moving onto another moves nothing and deletes nothing');
  assert.equal(onto.index, 2);
  assert.equal(onto.target.keyframes[2].value, 3, 'the value in the same patch is still written');
  assert.equal(updateKeyframe(moved.target, 2, { time: 900 }).index, 2, 'its own time is not "taken"');
  assert.equal(removeKeyframe(onto.target, 0).keyframes.length, 2);
  assert.equal(updateKeyframe(target, 9, { time: 1 }).index, -1);
  const tinted = updateKeyframe(colour([{ time: 0, value: 'FF000000' }]), 0, { value: 'rgba(255, 0, 0, 1)' });
  assert.equal(tinted.target.keyframes[0].value, 'FFFF0000', 'a colour value is stored as AARRGGBB whatever came in');
});

// --- Triggers -----------------------------------------------------------------------------------

test('a state trigger fires on entering its state, from any or a named state, and holds while it stays', () => {
  const hover = { trigger: { type: 'stateChange', from: ['*'], to: ['hover'] } };
  assert.equal(triggerFires(hover, [], ['hover']), true);
  assert.equal(triggerFires(hover, ['hover'], ['hover', 'pressed']), false, 'already there');
  assert.equal(triggerFires(hover, ['hover'], []), false, 'leaving is not entering');
  assert.equal(triggerFires({ trigger: { type: 'stateChange', from: ['pressed'], to: ['hover'] } }, [], ['hover']), false);
  assert.equal(triggerFires({ trigger: { type: 'stateChange', from: ['pressed'], to: ['hover'] } }, ['pressed'], ['hover']), true);
  assert.equal(triggerFires({ trigger: { type: 'stateChange', to: ['*'] } }, ['hover'], []), true, '* is any change');
  assert.equal(triggerFires({ trigger: { type: 'valueChange' } }, [], ['hover']), false);
  assert.equal(triggerHeld(hover, ['hover', 'pressed']), true);
  // The runtime names active states as the States keys are written; the tab writes them lower-cased.
  assert.equal(triggerFires(hover, [], ['Hover']), true, 'a capital in the key of the state still matches');
  assert.equal(triggerHeld(hover, ['Hover']), true);
  // "default" is the control at rest.
  const fromRest = { trigger: { type: 'stateChange', from: ['default'], to: ['hover'] } };
  assert.equal(triggerFires(fromRest, [], ['Hover']), true);
  assert.equal(triggerFires(fromRest, ['Pressed'], ['Pressed', 'Hover']), false);
  const toRest = { trigger: { type: 'stateChange', to: ['default'] } };
  assert.equal(triggerFires(toRest, ['Hover'], []), true);
  assert.equal(triggerFires(toRest, [], []), false);
  assert.equal(triggerHeld(toRest, []), true);
  assert.equal(triggerHeld(hover, ['pressed']), false);
  assert.equal(triggerHeld({ trigger: { to: ['*'] } }, ['hover']), false, 'nothing specific to hold on');
});

// The test above passes lower-case names on both sides. The runtime does not: it hands over the
// States section's keys as written ("Hover"), while the tab writes a trigger's states lower-cased.
// Compared as written, a sequence on a state never started in the app. Held here with the states a
// real knob reports.
test('a state trigger matches the states the runtime reports, whatever their case', async () => {
  const { createControl } = await import('../src/CE_Application/models/componentTypes.js');
  const { resolveInteractiveControl } = await import('../src/CE_Application/utils/interactionRuntime.js');
  const knob = createControl('Knob');
  const resting = resolveInteractiveControl(knob, {}).runtime.activeStates;
  const hovered = resolveInteractiveControl(knob, { hover: true }).runtime.activeStates;
  assert.ok(hovered.includes('Hover'), `the runtime reports ${hovered.join(', ')}`);
  const written = { trigger: { type: 'stateChange', from: ['*'], to: ['hover'] } };
  assert.equal(triggerFires(written, resting, hovered), true, 'as the tab writes it');
  assert.equal(triggerHeld(written, hovered), true);
  assert.equal(triggerFires({ trigger: { type: 'stateChange', from: ['*'], to: ['Hover'] } }, resting, hovered), true, 'as a hand-written file might');
});

// --- The timeline -------------------------------------------------------------------------------

test('the easing a keyframe arrives with is the same bezier the CSS transition gets', () => {
  const out = easingFunction('outQuad');
  assert.equal(out(0), 0);
  assert.equal(out(1), 1);
  assert.ok(out(0.25) > 0.25, 'out-easing is fast at the start');
  assert.equal(easingFunction('nonsense')(0.3), 0.3, 'unknown is linear');
  assert.ok(EASING_BEZIERS.outQuad);
});

test('the timeline poses every track at any time, holds before the first keyframe and after the last', () => {
  const animation = sequence();
  const at = (t) => sampleKeyframes(anime, animation, t);
  assert.deepEqual(at(0), { 'Parts.face.Layout.rotation': 0, 'Parts.face.Background.Fill.colour': 'FFFF0000', 'Parts.face.opacity': 0.5 });
  assert.equal(at(250)['Parts.face.Layout.rotation'], 45, 'linear to 90 at 500');
  assert.ok(Math.abs(at(500)['Parts.face.Layout.rotation'] - 90) < 0.001);
  assert.equal(at(100)['Parts.face.Background.Fill.colour'], 'FFFF0000', 'held until its first keyframe at 200');
  assert.equal(at(500)['Parts.face.Background.Fill.colour'], 'FFB400B4', 'halfway red to blue, linear');
  assert.equal(at(900)['Parts.face.Background.Fill.colour'], 'FF0000FF', 'held after the last');
  assert.equal(at(1000)['Parts.face.opacity'], 0.5, 'one keyframe is a constant');
  assert.ok(Math.abs(at(1000)['Parts.face.Layout.rotation']) < 0.001, 'back to 0 at the end');
  const built = buildKeyframeTimeline(anime, sequence({ duration: 2000 }));
  assert.equal(built.duration, 2000, 'the axis runs the full length even when the keyframes end early');
  assert.equal(built.tracks.length, 3);
  assert.equal(buildKeyframeTimeline(anime, { targets: [{ path: '', keyframes: [{ time: 0, value: 1 }] }] }).tracks.length, 0, 'a track with no path is skipped');
});

test('keyframeAnimations lists only enabled keyframes animations', () => {
  const control = controlWith({ a: sequence(), b: sequence({ enabled: false }), c: { kind: 'keyframes', targets: [] }, d: null });
  assert.deepEqual(keyframeAnimations(control).map(([name]) => name), ['a']);
  assert.deepEqual(keyframeAnimations({ _children: { Animations: { enabled: false, _children: { a: sequence() } } } }), []);
});

// --- The player ---------------------------------------------------------------------------------

test('entering the state plays the sequence into the overlay store; leaving it clears the pose', async () => {
  useAnime(anime);
  const control = controlWith({ glow: sequence() });
  syncKeyframePlayer('c', control, { activeStates: [], valueNormalized: 0 });
  assert.equal(get(keyframeOverlays).c, undefined, 'mounting fires nothing');

  syncKeyframePlayer('c', control, { activeStates: ['hover'], valueNormalized: 0 });
  await sleep(250);
  const mid = get(keyframeOverlays).c;
  assert.ok(mid, 'the overlay is being written');
  assert.ok(mid['Parts.face.Layout.rotation'] > 10 && mid['Parts.face.Layout.rotation'] < 90, `rotation on its way: ${mid['Parts.face.Layout.rotation']}`);
  assert.equal(mid['Parts.face.opacity'], 0.5);

  // Node's clock for anime.js is a timer, not a frame, and runs a little slow: wait well past the end.
  await sleep(1400);
  const end = get(keyframeOverlays).c;
  assert.ok(end, 'held on the last frame while hover stays');
  assert.ok(Math.abs(end['Parts.face.Layout.rotation']) < 0.5, `landed: ${end['Parts.face.Layout.rotation']}`);

  syncKeyframePlayer('c', control, { activeStates: [], valueNormalized: 0 });
  assert.equal(get(keyframeOverlays).c, undefined, 'hover left: the pose went with it');
  assert.ok(keyframePlayerFor('c'));
  disposeKeyframePlayer('c');
  assert.equal(keyframePlayerFor('c'), null);
});

test('a sequence that does not hold clears itself at the end; a value trigger follows the value', async () => {
  useAnime(anime);
  const control = controlWith({
    blink: sequence({ hold: false, duration: 200, targets: [rotation([{ time: 0, value: 0 }, { time: 200, value: 10, easing: 'linear' }])] }),
    sweep: sequence({ trigger: { type: 'valueChange', source: 'value.normalized' }, targets: [rotation([{ time: 0, value: 0 }, { time: 1000, value: 100, easing: 'linear' }])] }),
  });
  syncKeyframePlayer('v', control, { activeStates: [], valueNormalized: 0.25 });
  await sleep(20);
  assert.equal(get(keyframeOverlays).v['Parts.face.Layout.rotation'], 25, 'the value trigger poses on mount');

  syncKeyframePlayer('v', control, { activeStates: ['hover'], valueNormalized: 0.25 });
  await sleep(60);
  assert.ok(get(keyframeOverlays).v['Parts.face.Layout.rotation'] > 0, 'the blink is running on top');
  await sleep(600);
  assert.equal(get(keyframeOverlays).v['Parts.face.Layout.rotation'], 25, 'the blink cleared itself; the sweep remains');

  syncKeyframePlayer('v', control, { activeStates: ['hover'], valueNormalized: 0.5 });
  await sleep(20);
  assert.equal(get(keyframeOverlays).v['Parts.face.Layout.rotation'], 50);

  syncKeyframePlayer('v', control, { activeStates: ['hover'], valueNormalized: 0.5, enabled: false });
  assert.equal(get(keyframeOverlays).v, undefined, 'animations off: nothing posed');
  disposeKeyframePlayer('v');
});

test('the scrub poses a control with no player at all, and is cleared on its own', async () => {
  useAnime(anime);
  scrubKeyframes('s', 'glow', sequence(), 250);
  await sleep(20);
  assert.equal(get(keyframeOverlays).s['Parts.face.Layout.rotation'], 45);
  scrubKeyframes('s', 'glow', sequence(), 500);
  assert.ok(Math.abs(get(keyframeOverlays).s['Parts.face.Layout.rotation'] - 90) < 0.001, 'the same build seeks again');
  clearKeyframeScrub('s');
  assert.equal(get(keyframeOverlays).s, undefined);
});

test('the playhead pose outlives a drawing of the control, and gives way to its own animation playing', async () => {
  useAnime(anime);
  const control = controlWith({ glow: sequence() });
  const canvas = {};
  const stage = {};
  syncKeyframePlayer('o', control, { activeStates: [], valueNormalized: 0, owner: canvas });
  syncKeyframePlayer('o', control, { activeStates: [], valueNormalized: 0, owner: stage });
  scrubKeyframes('o', 'glow', control._children.Animations._children.glow, 250);
  await sleep(20);
  assert.equal(get(keyframeOverlays).o['Parts.face.Layout.rotation'], 45, 'posed at the playhead');

  // The stage performs the trigger: the animation moves, and is what shows, though the playhead
  // still holds its pose for the same tracks.
  syncKeyframePlayer('o', control, { activeStates: ['hover'], valueNormalized: 0, owner: stage });
  await sleep(120);
  const playing = get(keyframeOverlays).o['Parts.face.Layout.rotation'];
  assert.ok(playing > 0 && playing < 45, `the run shows, not the playhead's 45: ${playing}`);
  // Moving the playhead takes the pose back.
  scrubKeyframes('o', 'glow', control._children.Animations._children.glow, 500);
  assert.ok(Math.abs(get(keyframeOverlays).o['Parts.face.Layout.rotation'] - 90) < 0.001, 'the playhead moved last');
  syncKeyframePlayer('o', control, { activeStates: [], valueNormalized: 0, owner: stage });

  // The stage goes; the canvas is still drawing the control, and the playhead has not moved.
  disposeKeyframePlayer('o', stage);
  assert.ok(keyframePlayerFor('o'), 'one drawing leaving does not take the player from the other');
  assert.ok(Math.abs(get(keyframeOverlays).o['Parts.face.Layout.rotation'] - 90) < 0.001);
  disposeKeyframePlayer('o', canvas);
  assert.equal(keyframePlayerFor('o'), null);
  assert.ok(Math.abs(get(keyframeOverlays).o['Parts.face.Layout.rotation'] - 90) < 0.001, 'the pose is the tab\'s to clear');
  clearKeyframeScrub('o');
  assert.equal(get(keyframeOverlays).o, undefined);
});

test('a sequence that follows the value leaves a mainValue track out; other channels and frames play', () => {
  const animation = sequence({
    trigger: { type: 'valueChange', source: 'value.normalized' },
    targets: [
      { path: 'ValueChannels.mainValue', properties: ['channel'], keyframes: [{ time: 0, value: 0 }, { time: 1000, value: 1, easing: 'linear' }] },
      { path: 'ValueChannels.glow', properties: ['channel'], keyframes: [{ time: 0, value: 0 }, { time: 1000, value: 10, easing: 'linear' }] },
      { path: 'Parts.strip.Image.frameIndex', properties: ['frame'], keyframes: [{ time: 0, value: 0 }, { time: 1000, value: 7, easing: 'linear' }] },
    ],
  });
  const pose = sampleKeyframes(anime, animation, 500);
  assert.deepEqual(Object.keys(pose), ['ValueChannels.glow', 'Parts.strip.Image.frameIndex']);
  assert.equal(pose['ValueChannels.glow'], 5);
  assert.equal(pose['Parts.strip.Image.frameIndex'], 3.5, 'the renderer rounds the frame');
  const played = sampleKeyframes(anime, { ...animation, trigger: { type: 'stateChange', to: ['hover'] } }, 500);
  assert.equal(played['ValueChannels.mainValue'], 0.5, 'a state-triggered sequence may drive the value');
});

test('the ruler says its unit: milliseconds under a second, seconds from there', () => {
  assert.equal(formatAxisLabel(0), '0 ms');
  assert.equal(formatAxisLabel(250), '250 ms');
  assert.equal(formatAxisLabel(999.6), '1000 ms');
  assert.equal(formatAxisLabel(1000), '1 s');
  assert.equal(formatAxisLabel(1500), '1.5 s');
  assert.equal(formatAxisLabel(2250), '2.25 s');
  assert.equal(formatAxisLabel('x'), '0 ms');
});

test('a Show / hide track poses true or false, never a number between', () => {
  const animation = sequence({ targets: [{ path: 'Parts.face.visible', properties: ['visibility'], keyframes: [{ time: 0, value: true }, { time: 1000, value: 0, easing: 'linear' }] }] });
  assert.equal(sampleKeyframes(anime, animation, 0)['Parts.face.visible'], true, 'the seeded true is 1');
  assert.equal(sampleKeyframes(anime, animation, 400)['Parts.face.visible'], true);
  assert.equal(sampleKeyframes(anime, animation, 600)['Parts.face.visible'], false);
  assert.equal(sampleKeyframes(anime, animation, 1000)['Parts.face.visible'], false);
});

test('a value-following sequence shows over the playhead when the value moves, and not when it is only rebuilt', async () => {
  useAnime(anime);
  const sweep = sequence({ trigger: { type: 'valueChange', source: 'value.normalized' }, targets: [rotation([{ time: 0, value: 0 }, { time: 1000, value: 100, easing: 'linear' }])] });
  const control = controlWith({ sweep });
  const rotationOf = () => get(keyframeOverlays).f?.['Parts.face.Layout.rotation'];
  syncKeyframePlayer('f', control, { activeStates: [], valueNormalized: 0.25 });
  await sleep(20);
  scrubKeyframes('f', 'sweep', sweep, 800);
  await sleep(20);
  assert.equal(rotationOf(), 80, 'the playhead poses it');
  syncKeyframePlayer('f', control, { activeStates: [], valueNormalized: 0.5 });
  await sleep(20);
  assert.equal(rotationOf(), 50, 'the value moved: the control follows it');
  scrubKeyframes('f', 'sweep', sweep, 100);
  assert.equal(rotationOf(), 10, 'the playhead moved: it poses again');
  // An edit rebuilds both. The value did not move, so the playhead keeps the pose.
  const edited = { ...sweep, duration: 2000 };
  const next = controlWith({ sweep: edited });
  syncKeyframePlayer('f', next, { activeStates: [], valueNormalized: 0.5 });
  scrubKeyframes('f', 'sweep', edited, 100);
  await sleep(30);
  assert.equal(rotationOf(), 10, 'an edit does not hand the pose to the value');
  clearKeyframeScrub('f');
  disposeKeyframePlayer('f');
});

test('a sequence that fires lights the tab\u2019s lamp', async () => {
  useAnime(anime);
  const { animationActivity } = await import('../src/CE_Application/stores/animationActivity.js');
  const control = controlWith({ glow: sequence() });
  syncKeyframePlayer('l', control, { activeStates: [], valueNormalized: 0 });
  syncKeyframePlayer('l', control, { activeStates: ['Hover'], valueNormalized: 0 });
  assert.deepEqual(get(animationActivity).l?.names, ['glow']);
  disposeKeyframePlayer('l');
});

test('several keyframes move together or not at all, and say where they ended up', async () => {
  const { shiftKeyframes, removeKeyframes } = await import('../src/CE_Application/utils/keyframeModel.js');
  const target = rotation([{ time: 0, value: 0 }, { time: 100, value: 1 }, { time: 200, value: 2 }, { time: 500, value: 5 }]);
  const moved = shiftKeyframes(target, [1, 2], 350);
  assert.equal(moved.moved, true);
  assert.deepEqual(moved.target.keyframes.map((k) => k.time), [0, 450, 500, 550], 'past the one that stayed');
  assert.deepEqual(moved.indexes, [1, 3], 'each one\u2019s new place, in the order asked');
  assert.deepEqual(moved.target.keyframes.map((k) => k.value), [0, 1, 5, 2]);

  const onto = shiftKeyframes(target, [1, 2], 300);
  assert.equal(onto.moved, false, 'one would land on the keyframe at 500');
  assert.deepEqual(onto.target.keyframes.map((k) => k.time), [0, 100, 200, 500]);
  assert.equal(shiftKeyframes(target, [1, 2], -150).moved, false, 'one would go before 0');
  assert.equal(shiftKeyframes(target, [0, 1, 2, 3], 100).moved, true, 'all of them: nothing stays to land on');
  assert.equal(shiftKeyframes(target, [1, 2], 100).moved, true, 'onto each other\u2019s old places is fine: both move');
  assert.equal(shiftKeyframes(target, [], 100).moved, false);
  assert.equal(shiftKeyframes(target, [1], 0).moved, false);

  assert.deepEqual(removeKeyframes(target, [0, 2]).keyframes.map((k) => k.time), [100, 500]);
  assert.deepEqual(removeKeyframes(target, []).keyframes.length, 4);
});
