// sceneModel.test.js — panel scenes: clips on any controls on one time axis, played through the
// engines every control's animations already play through (the Animation Designer, step 5).

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

import { cleanScene, cleanClip, cleanTrigger, cleanSceneList, newSceneId } from '../src/CE_Application/utils/sceneFormat.js';
import {
  SCENE_EFFECTS, sceneEffect, effectFromPreset, newScene, newClip, addClip, moveClip, resizeClip, removeClip,
  duplicateClip, setClipEffect, snapTime, tracksOf, controlScenes, ownClipPatch, clipAnimation, sceneControlOutput,
  mergeKeyframeOutputs, targetLabel, sceneTouchesControl,
} from '../src/CE_Application/utils/sceneModel.js';
import { sceneControlIds } from '../src/CE_Application/utils/sceneFormat.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { textPieceStyles } from '../src/CE_Application/utils/textEffects.js';

const control = (type, id, name = id) => {
  const c = createControl(type);
  c._children.Core.id = id;
  c._children.Core.name = name;
  return c;
};
const ids = (prefix) => { let n = 0; return { id: `${prefix}_${++n}` }; };

function intro() {
  let scene = newScene('Panel opens', { type: 'panelOpen' }, { id: 'sc_intro' });
  scene = addClip(scene, newClip({ controlId: 'wave', target: 'Text', start: 400, length: 900, effect: sceneEffect('text:typewriter:in').effect }, { id: 'cl_type' }));
  scene = addClip(scene, newClip({ controlId: 'cutoff', target: 'Transform', start: 0, length: 500, effect: sceneEffect('move:fadeIn').effect }, { id: 'cl_fade' }));
  scene = addClip(scene, newClip({ controlId: 'cutoff', target: 'Transform', start: 1200, length: 400, effect: sceneEffect('move:pulse').effect }, { id: 'cl_pulse' }));
  return scene;
}

test('a scene and its clips are read and checked; what does not read is dropped, never half-kept', () => {
  assert.equal(cleanScene({ name: 'x' }), null, 'no id');
  const scene = cleanScene({
    id: 'sc_a', name: '  Intro\u0007 ', trigger: { type: 'nonsense' }, length: -5, loop: 'yes',
    clips: [
      { id: 'c1', controlId: 'k', target: 'Text', start: 100, length: 300, effect: { kind: 'text', effect: 'roll', duration: 200, trigger: { type: 'always' }, preset: { id: 'x' } } },
      { id: 'c2', controlId: 'k', target: 'Background.Fill.colour', effect: { kind: 'keyframes' } },
      { id: 'c3', controlId: 'k', target: 'Transform', effect: { kind: 'transition' } },
      { id: 'c4', controlId: 'k', target: 'Parts.bodyCap', start: 0, length: 5, effect: { kind: 'keyframes', duration: 999 } },
    ],
  });
  assert.equal(scene.name, 'Intro');
  assert.deepEqual(scene.trigger, { type: 'script' });
  assert.equal(scene.loop, false);
  assert.deepEqual(scene.clips.map((clip) => clip.id), ['c1', 'c4']);
  assert.equal(scene.clips[0].effect.duration, 200, 'a text clip keeps each piece\'s duration');
  assert.equal(scene.clips[0].effect.trigger, undefined, 'the clip says when, not its effect');
  assert.equal(scene.clips[0].effect.preset, undefined);
  assert.equal(scene.clips[1].effect.duration, undefined, 'a keyframe clip lasts as long as the clip');
  assert.equal(scene.clips[1].length, 10, 'at least 10 ms');
  assert.ok(scene.length >= 400, 'never shorter than its clips');
  assert.deepEqual(cleanTrigger({ type: 'state', controlId: 'k', to: 'Hover' }), { type: 'state', controlId: 'k', to: 'hover' });
  assert.deepEqual(cleanTrigger({ type: 'beat', every: 400 }), { type: 'beat', every: 64 });
  assert.equal(cleanSceneList([{ id: 'a' }, { id: 'a' }, { id: 'b' }]).length, 2, 'ids unique');
  assert.match(newSceneId('sc'), /^sc_[a-z0-9]{10}$/);
});

test('the library: every text effect in and out, moves and paint, each going where it plays', () => {
  assert.equal(SCENE_EFFECTS.filter((entry) => entry.effect.kind === 'text').length, 24, 'twelve effects, in and out');
  assert.equal(sceneEffect('text:reel:in').category, 'Swap', 'a reel reads as a change of words');
  assert.equal(sceneEffect('text:odometer:in').category, 'Swap', 'and an odometer, the letters that changed');
  assert.equal(sceneEffect('text:fan:in').category, 'Text');
  assert.equal(sceneEffect('text:push:out').category, 'Swap');
  assert.equal(sceneEffect('text:explode:in').category, 'Text');
  assert.equal(sceneEffect('paint:sheen').effect.frames[1].shift, 100);
  // A Pattern effect's place is a pattern of the control's, named when it is placed ('Patterns' alone).
  for (const entry of SCENE_EFFECTS) assert.ok(cleanClip({ id: 'c', controlId: 'k', target: entry.target === 'Patterns' ? 'Patterns.pattern1' : entry.target, effect: entry.effect }), entry.id);
  const mine = effectFromPreset({ animations: { glow: { _type: 'Animation', kind: 'keyframes', duration: 900, trigger: { type: 'always' }, targets: [{ path: 'Parts.cap' }], frames: [{ at: 0, opacity: 1 }] } } });
  assert.equal(mine.length, 900);
  assert.equal(mine.target, 'Parts.cap');
  assert.equal(mine.effect.trigger, undefined);
});

test('clips move, stretch, copy and go, on a grid; tracks group them by control and place', () => {
  let scene = intro();
  scene = moveClip(scene, 'cl_pulse', 1234, 10);
  assert.equal(scene.clips.find((clip) => clip.id === 'cl_pulse').start, 1230);
  scene = resizeClip(scene, 'cl_pulse', 3, 10);
  assert.equal(scene.clips.find((clip) => clip.id === 'cl_pulse').length, 10);
  scene = duplicateClip(scene, 'cl_fade', 2000);
  assert.equal(scene.clips.length, 4);
  assert.ok(scene.length >= 2500, 'the scene grows to hold what is in it');
  scene = removeClip(scene, 'cl_type');
  scene = setClipEffect(scene, 'cl_fade', { easing: 'linear' });
  assert.equal(scene.clips.find((clip) => clip.id === 'cl_fade').effect.easing, 'linear');
  assert.equal(snapTime(-50), 0);

  const controls = [control('Label', 'wave', 'Wave'), control('Knob', 'cutoff', 'Cutoff')];
  const tracks = tracksOf(intro(), controls);
  assert.deepEqual(tracks.map((track) => [track.control, track.label, track.clips.map((clip) => clip.id)]),
    [['Wave', 'Text', ['cl_type']], ['Cutoff', 'Whole control', ['cl_fade', 'cl_pulse']]]);
  assert.equal(targetLabel('Parts.bodyCap'), 'Body › Cap');
  const gone = tracksOf(intro(), [control('Label', 'wave', 'Wave')]);
  assert.ok(gone.find((track) => track.controlId === 'cutoff').missing, 'a clip whose control is gone is shown, not dropped');
});

test('a control\'s own animations are scenes too: one animation, two views', () => {
  const button = control('Button', 'btn', 'Start');
  button._children.Animations._children = {
    blink: { kind: 'keyframes', delay: 200, duration: 900, iterations: 'infinite', trigger: { type: 'always' }, targets: [{ path: 'Transform' }], frames: [{ at: 0, opacity: 1 }] },
    lift: { kind: 'transition', duration: 120 },
  };
  const [own] = controlScenes([button]);
  assert.equal(controlScenes([button]).length, 1, 'a transition has no time of its own to show');
  assert.equal(own.name, 'Start · blink');
  assert.equal(own.loop, true);
  assert.deepEqual([own.clips[0].start, own.clips[0].length, own.clips[0].target], [200, 900, 'Transform']);
  assert.deepEqual(ownClipPatch(own, { ...own.clips[0], start: 300, length: 600 }), { 'Animations.blink.delay': 300, 'Animations.blink.duration': 600 });
});

test('posed frame after frame, a scene changes only its timing; an edited clip is read again', () => {
  // A scene a hand or a clock drives is posed on every frame it moves, each control asking again
  // (sceneRuntime.js plays(), CanvasControl's sceneKeyframes). Each clip is read once, by its object.
  const scene = intro();
  const early = sceneControlOutput(scene, 'cutoff', { at: 100 });
  const late = sceneControlOutput(scene, 'cutoff', { at: 1300 });
  assert.equal(early.rules, late.rules, 'the same @keyframes whatever the moment');
  const names = (output) => output.parts.get('').map((value) => value.split(' ')[0]);
  assert.deepEqual(names(early), names(late));
  assert.notDeepEqual(early.parts.get(''), late.parts.get(''), 'only where each is posed differs');

  // What an output says it moves is its own: changing it changes nothing the next pose sees.
  const before = early.moved.get('moves:').map((set) => [...set].sort());
  early.moved.get('moves:')[0].add('rotate');
  assert.deepEqual(sceneControlOutput(scene, 'cutoff', { at: 100 }).moved.get('moves:').map((set) => [...set].sort()), before);

  // Edited, a clip is a new object (setClipEffect, moveClip), and what it draws is read again.
  const edited = setClipEffect(scene, 'cl_pulse', { frames: [{ at: 0, scale: 1 }, { at: 1, scale: 2.5 }] });
  const redrawn = sceneControlOutput(edited, 'cutoff', { at: 1300 });
  assert.match(redrawn.rules, /scale:2\.5/);
  assert.notEqual(redrawn.rules, late.rules);
  assert.equal(sceneControlOutput(scene, 'cutoff', { at: 1300 }).rules, late.rules, 'the scene as it was draws as it did');
  // And the order on a control comes from the scene it is asked of: moved after the pulse, the fade
  // is laid over it.
  const reordered = sceneControlOutput(moveClip(scene, 'cl_fade', 2000), 'cutoff', { at: 0 });
  assert.match(reordered.parts.get('')[0], /^ce-kf-\S+ 400ms /, 'the pulse first');
  assert.match(reordered.parts.get('')[1], /^ce-kf-\S+ 500ms /, 'then the fade');
});

test('a clip plays as an animation the players read, its start its delay; posed, it is paused there', () => {
  const scene = intro();
  const node = clipAnimation(scene.clips.find((clip) => clip.id === 'cl_pulse'));
  assert.deepEqual([node.kind, node.delay, node.duration, node.iterations, node.targets[0].path], ['keyframes', 1200, 400, 1, 'Transform']);

  const played = sceneControlOutput(scene, 'cutoff');
  assert.equal(played.parts.get('').length, 2);
  assert.match(played.parts.get('')[1], / 400ms cubic-bezier\([^)]*\) 1200ms 1 normal both$/);
  const posed = sceneControlOutput(scene, 'cutoff', { at: 1300 });
  assert.match(posed.parts.get('')[1], / 400ms cubic-bezier\([^)]*\) -100ms 1 normal both paused$/, 'a tenth of a second into the pulse');
  assert.match(posed.rules, /@keyframes ce-kf-/);
  assert.equal(sceneControlOutput(scene, 'nobody'), null);

  const words = sceneControlOutput(scene, 'wave', { at: 500 });
  const [item] = words.texts.get('');
  assert.equal(item.at, 500);
  const styles = textPieceStyles(item.effect, [{ text: 'W', animated: true }, { text: 'a', animated: true }], { phase: 'a', at: item.at });
  assert.match(styles[0], /-100ms 1 normal backwards paused;$/, 'each letter posed at the playhead');
});

test('a clip that is the whole of a running loop loops by itself, as one animation for as long as the loop runs', () => {
  let scene = { ...newScene('Rain', { type: 'panelOpen' }, { id: 'sc_rain' }), loop: true, length: 1000 };
  scene = addClip(scene, newClip({ controlId: 'drop', target: 'Transform', start: 0, length: 1000, effect: sceneEffect('move:fadeIn').effect }, { id: 'cl_all' }));
  scene = addClip(scene, newClip({ controlId: 'drop', target: 'Transform', start: 200, length: 400, effect: sceneEffect('move:fadeIn').effect }, { id: 'cl_part' }));
  const names = (out) => out.parts.get('').map((part) => part.split(' ')[0]);
  const lap1 = sceneControlOutput(scene, 'drop', { phase: 'a', run: 'a' });
  const lap2 = sceneControlOutput(scene, 'drop', { phase: 'b', run: 'a' });
  assert.match(lap1.parts.get('')[0], / 1000ms .* 0ms infinite normal both$/);
  assert.match(names(lap1)[0], /-la$/, 'named for its run');
  assert.equal(names(lap2)[0], names(lap1)[0], 'so going round leaves it running');
  assert.match(lap1.parts.get('')[1], / 200ms 1 normal /, 'a clip of part of the loop plays once a lap');
  assert.notEqual(names(lap2)[1], names(lap1)[1], 'and again each lap');
  assert.notEqual(names(sceneControlOutput(scene, 'drop', { phase: 'b', run: 'b' }))[0], names(lap1)[0], 'a new run starts it afresh');
  for (const [why, out] of [
    ['posed', sceneControlOutput(scene, 'drop', { at: 300, run: 'a' })],
    ['with no run to keep it by', sceneControlOutput(scene, 'drop', { phase: 'a' })],
    ['in a scene that does not loop', sceneControlOutput({ ...scene, loop: false }, 'drop', { phase: 'a', run: 'a' })],
  ]) assert.doesNotMatch(out.parts.get('')[0], /infinite/, why);
});

test('whether a scene moves a control, and which controls a panel\'s scenes need live: those moved, and the one a clock listens to', () => {
  const scene = intro();
  assert.ok(sceneTouchesControl(scene, 'cutoff'));
  assert.ok(!sceneTouchesControl(scene, 'nobody'));
  const dragged = { ...newScene('Drag', { type: 'panelOpen' }, { id: 'sc_drag' }), clock: { source: 'value', controlId: 'pad' } };
  assert.deepEqual([...sceneControlIds([scene, dragged])].sort(), ['cutoff', 'pad', 'wave']);
});

test('a later scene takes over what it moves of an element, and leaves the rest to the earlier one', () => {
  const clip = (id, frames) => ({ id: `s_${id}`, clips: [{ id, controlId: 'key', target: 'Transform', start: 0, length: 200, effect: { kind: 'keyframes', easing: 'linear', iterations: 1, direction: 'normal', frames } }] });
  const lit = sceneControlOutput(clip('lit', [{ at: 0, fill: 'FFFFC98A' }, { at: 1, fill: 'FFFFC98A' }]), 'key', { at: 200 });
  const dark = sceneControlOutput(clip('dark', [{ at: 0, fill: 'FFFFC98A' }, { at: 1, fill: 'FFE9E7E2' }]), 'key', { at: 200 });
  const moving = sceneControlOutput(clip('move', [{ at: 0, x: 0, opacity: 1 }, { at: 1, x: 40, opacity: 0.5 }]), 'key', { at: 200 });
  const fading = sceneControlOutput(clip('fade', [{ at: 0, opacity: 0 }, { at: 1, opacity: 1 }]), 'key', { at: 200 });
  const own = { parts: new Map([['', ['own 1s']]]), colours: new Map([['', { paint: ['own paint'], shape: [], stroke: [], text: [], gradient: [], image: [] }]]), texts: new Map(), rules: '', fired: [], key: '' };
  const drawn = [lit, dark, moving, fading].reduce((acc, out) => mergeKeyframeOutputs(acc, out), own);
  const paint = drawn.colours.get('').paint;
  assert.equal(paint.length, 2, 'the control\'s own paint kept; of the two scenes on it, the later alone');
  assert.equal(paint[0], 'own paint');
  assert.equal(paint[1], dark.colours.get('').paint[0], 'let go after the note: the dark one');
  assert.equal(mergeKeyframeOutputs(mergeKeyframeOutputs(own, dark), lit).colours.get('').paint[1], lit.colours.get('').paint[0], 'and the other way round');
  // The fade moves opacity only; the move before it, opacity and place: the move stays for its place.
  assert.deepEqual(drawn.parts.get(''), ['own 1s', moving.parts.get('')[0], fading.parts.get('')[0]]);
  assert.equal(mergeKeyframeOutputs(fading, moving).parts.get('').length, 1, 'a move that also fades takes the fade over');
});

test('a scene\'s output joins what the control plays of its own, changing neither', () => {
  const own = { parts: new Map([['', ['own 1s']]]), colours: new Map(), texts: new Map(), rules: '@own', fired: ['x'], key: 'k' };
  const scene = sceneControlOutput(intro(), 'cutoff', { at: 0 });
  const merged = mergeKeyframeOutputs(own, scene);
  assert.equal(merged.parts.get('').length, 3);
  assert.equal(merged.parts.get('')[0], 'own 1s');
  assert.match(merged.rules, /^@own\n@keyframes/);
  assert.deepEqual(merged.fired, ['x']);
  assert.equal(own.parts.get('').length, 1, 'the control\'s own output is not changed');
  assert.equal(mergeKeyframeOutputs(own, null), own);
});

test('the scene format imports nothing, so the saved document can read scenes under plain Node', () => {
  const source = readFileSync(new URL('../src/CE_Application/utils/sceneFormat.js', import.meta.url), 'utf8');
  assert.equal(/^\s*import\s/m.test(source), false);
});

test('a clip turns the whole control about the point it names; the control\'s own rotation stays about its middle', async () => {
  const { readOrigin, animationDeclaration, readKeyframes } = await import('../src/CE_Application/utils/keyframeAnimation.js');
  const { sceneControlOutput, mergeKeyframeOutputs, setClipEffect } = await import('../src/CE_Application/utils/sceneModel.js');
  assert.equal(readOrigin({}), null, 'the middle by default');
  assert.equal(readOrigin({ origin: { x: 0.5, y: 0.5 } }), null, 'the middle said is the middle');
  assert.deepEqual(readOrigin({ origin: { x: 0.5, y: 1 } }), { x: 0.5, y: 1 });
  assert.deepEqual(readOrigin({ origin: { x: -3, y: 'x' } }), { x: 0, y: 0.5 }, 'held to the box');
  const sway = { kind: 'keyframes', origin: { x: 0.5, y: 1 }, frames: [{ at: 0, rotate: -10 }, { at: 1, rotate: 10 }] };
  assert.deepEqual(readKeyframes({ ...sway, duration: 800 }, 'sway').origin, { x: 0.5, y: 1 });
  const scene = { id: 'g', name: 'Gust', length: 1000, clips: [{ id: 'c1', controlId: 'pine', target: 'Transform', start: 0, length: 1000, effect: sway }] };
  const out = sceneControlOutput(scene, 'pine', { at: 500 });
  assert.deepEqual(out.origins.get(''), { x: 0.5, y: 1 });
  assert.match(animationDeclaration(out.parts.get(''), { origin: out.origins.get('') }), /^transform-origin:50% 100%;animation:/);
  assert.match(animationDeclaration(out.parts.get('')), /^animation:/, 'with none, nothing is said and the middle stands');
  assert.deepEqual(mergeKeyframeOutputs({ parts: new Map([['', ['own 1s']]]), origins: new Map([['', { x: 0, y: 0 }]]) }, out).origins.get(''), { x: 0.5, y: 1 }, 'the scene that moves it says');
  const back = setClipEffect(scene, 'c1', { origin: undefined });
  assert.equal('origin' in back.clips[0].effect, false, 'set back to the middle, the key is gone');
  // CanvasControl writes the control's own transform about the middle while an origin is set.
  const source = (await import('node:fs')).readFileSync(new URL('../src/CE_Application/editor/CanvasControl.svelte', import.meta.url), 'utf8');
  assert.match(source, /transform:translate\(\$\{dx\}%, \$\{dy\}%\) \$\{transforms\.join\(' '\)\} translate\(\$\{-dx\}%, \$\{-dy\}%\);/);
});
