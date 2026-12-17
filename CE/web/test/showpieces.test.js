// showpieces.test.js — the Showpieces (scripts/showpiecePanels.js, written to CE/panels/Showpieces/
// by export-showcases.mjs; that the files are current and open with every clip on a control is
// showcaseCollections.test.js's). What each shows is what it says: the Reactor's scene follows its
// core's value and its script answers every marker within the core's range; the Night Drive's
// journey is a drag on the road that carries on when let go, its script turns the markers into a
// speed and a trip, and everything that comes down the road does so in perspective. The Deep Zoom's
// worlds are each ten times the last, drawn about the middle, so that each fills the panel as the one
// before it is ten times its size; the wheel is the dive and the knob at the bottom lights them all.
// The Storm's rain is as many drops as it is made with, each falling through a sheet the RAIN fader
// lets in in turn and the WIND knob leans, each a whole loop of its scene so that it loops by itself;
// its script turns the pointer's speed into wind and a click into lightning, and writes an
// instrument only when its reading changes.

import test from 'node:test';
import assert from 'node:assert/strict';

import { collectionPanel } from '../scripts/showcaseCollections.js';
import {
  REACTOR_SCRIPT, NIGHT_SCRIPT, ROAD, DEEP_SCRIPT, DIVE_SHAPE, STORM_SCRIPT, STORM_SHAPE, STORM_DROPS, stormPanel, fallFrames,
} from '../scripts/showpiecePanels.js';
import { patternNames, stopColour } from '../scripts/festivalKit.js';
import { gradientStopCSS } from '../src/CE_Application/utils/gradientCSS.js';
import { drawnValueFor } from '../src/CE_Application/utils/valueDrawn.js';
import { sceneControlOutput } from '../src/CE_Application/utils/sceneModel.js';

const named = (panel, name) => panel.controls.find((control) => control._children.Core.name === name);
const idOf = (panel, name) => named(panel, name)._children.Core.id;
const sceneNamed = (panel, name) => panel.animationScenes.find((scene) => scene.name === name);
const markerActions = (panel) => [...new Set(panel.animationScenes.flatMap((scene) => (scene.markers ?? []).map((marker) => marker.action)))];

/** A stand-in for a JavaScript panel script's world: what it calls, and what it sets up. */
function runScript(source, now = () => 0) {
  const calls = [];
  const actions = new Map();
  const watches = new Map();
  const timers = new Map();
  let nextTimer = 0;
  const ce = {
    components: {
      lcd: { text: (screen, row, words) => calls.push(['text', screen, row, words]) },
      meter: { value: (meter, value) => calls.push(['meter', meter, value]) },
    },
    anim: {
      to: (path, value, options) => calls.push(['to', path, value, options.duration]),
      seek: (scene, at) => calls.push(['seek', scene, at]),
      play: (scene) => calls.push(['play', scene]),
      pattern: (target, options) => calls.push(['pattern', target, options]),
    },
    time: { now },
  };
  const listeners = new Map();
  const api = {
    ce,
    defineAction: (name, fn) => actions.set(name, fn),
    watch: (path, fn) => watches.set(path, fn),
    after: (ms, fn) => { nextTimer += 1; timers.set(`t${nextTimer}`, { ms, fn }); return `t${nextTimer}`; },
    stopTimer: (id) => timers.delete(id),
    on: (target, event, fn) => listeners.set(`${target}.${event}`, fn),
    set: (path, value) => calls.push(['set', path, value]),
  };
  new Function(...Object.keys(api), source)(...Object.values(api));
  return { calls, actions, watches, timers, listeners };
}

test('the Reactor: its Output scene\'s playhead is the core\'s value, and its script answers every marker inside the core\'s range', () => {
  const panel = collectionPanel('showpieces', 'reactor');
  const core = named(panel, 'Core');
  const output = sceneNamed(panel, 'Output');
  assert.deepEqual([output.clock.source, output.clock.controlId], ['value', core._children.Core.id]);
  const { min, max } = core._children.Behavior;
  const { calls, actions } = runScript(REACTOR_SCRIPT);
  for (const action of markerActions(panel)) {
    assert.ok(actions.has(action), `the script defines ${action}`);
    actions.get(action)();
  }
  const moves = calls.filter(([kind]) => kind === 'to');
  assert.ok(moves.length >= 5, 'it starts the core, and every marker moves it');
  for (const [, path, value] of moves) {
    assert.equal(path, 'Core');
    assert.ok(value >= min && value <= max, `${value} is inside the core's ${min} to ${max}`);
  }
  // The screen reads the core as a percentage, from the core itself.
  assert.equal(named(panel, 'Status')._children.Display.valueSourceId, core._children.Core.id);
  // IGNITE is held to confirm, and its Executed state starts the ignition, which lets itself finish.
  const ignition = sceneNamed(panel, 'Ignition');
  assert.equal(named(panel, 'Ignite')._children.Behavior.subtype, 'hold_to_confirm');
  assert.deepEqual([ignition.trigger.type, ignition.trigger.controlId, ignition.trigger.to, ignition.again], ['state', idOf(panel, 'Ignite'), 'executed', 'finish']);
});

test('the Night Drive: the journey is a drag on the road, carried on when let go, with a marker every stretch of it', () => {
  const panel = collectionPanel('showpieces', 'night-drive');
  const journey = sceneNamed(panel, 'Journey');
  assert.deepEqual([journey.clock.source, journey.clock.controlId, journey.clock.direction, journey.clock.release], ['drag', idOf(panel, 'RoadTouch'), 'down', 'carry']);
  assert.equal(journey.clock.span, ROAD.SPAN, 'the road as long as it says');
  assert.equal(journey.clock.follow, 'fluid', 'flicks glide on and add up, without a surge and a brake each');
  assert.equal(journey.markers.filter((marker) => marker.action === 'mile').length, ROAD.MILES);
  const parallax = sceneNamed(panel, 'Parallax');
  assert.deepEqual([parallax.clock.source, parallax.clock.controlId], ['pointerX', idOf(panel, 'SkyTouch')]);
  const lights = sceneNamed(panel, 'Lights');
  assert.deepEqual([lights.clock.source, lights.clock.controlId], ['value', idOf(panel, 'Lights')]);
  // The two places the hand goes are over everything drawn in the view, the boot's curtain included,
  // so nothing drawn there takes a press or the pointer from them.
  const order = panel.controls.map((control) => control._children.Core.name);
  for (const touch of ['SkyTouch', 'RoadTouch']) {
    for (const under of ['Curtain', 'Title', 'RoadHint', 'Arrived', 'Sun', 'MountainsNear', 'Road', 'Dash1', 'PalmL1']) assert.ok(order.indexOf(touch) > order.indexOf(under), `${touch} is over ${under}`);
  }
});

test('the Night Drive\'s script: the sooner a marker follows the last, the faster the needle; when they stop, it falls back', () => {
  const panel = collectionPanel('showpieces', 'night-drive');
  let clock = 1000;
  const { calls, actions, watches, timers } = runScript(NIGHT_SCRIPT, () => clock);
  for (const action of markerActions(panel)) assert.ok(actions.has(action), `the script defines ${action}`);
  assert.deepEqual(calls.find(([kind]) => kind === 'seek'), ['seek', 'Parallax', 0.5], 'the view starts looking straight ahead');
  calls.length = 0;
  const speed = () => calls.filter(([kind]) => kind === 'meter').at(-1)[2];
  actions.get('mile')();
  clock += 40; actions.get('mile')();
  const fast = speed();
  clock += 160; actions.get('mile')();
  const slow = speed();
  assert.ok(fast > slow && slow > 0, `${fast} km/h, then ${slow}`);
  clock += 2; actions.get('mile')();
  assert.equal(speed(), 240, 'never past the end of the dial');
  assert.equal(timers.size, 1, 'one timer waits for the next marker, the last replaced');
  const [{ fn }] = timers.values();
  fn();
  assert.equal(speed(), 0);
  assert.deepEqual(calls.filter(([kind, screen, row]) => kind === 'text' && screen === 'Trip' && row === 2).at(-1), ['text', 'Trip', 2, 'ODO 0001.6 KM'], 'four markers, 1.6 km');
  // Every line it writes fits the screen it writes on.
  for (const action of ['dusk', 'night', 'city', 'arrive']) actions.get(action)();
  const cols = { Trip: named(panel, 'Trip')._children.Display.cols, Radio: named(panel, 'Radio')._children.Display.cols };
  // The radio names the station the dial is near, and static between them, once each.
  const tune = watches.get('Tune');
  for (const mhz of [88.3, 88.5, 90, 91.6, 95.1]) tune(mhz);
  assert.deepEqual(calls.filter(([kind, screen]) => kind === 'text' && screen === 'Radio').map(([, , , words]) => words), ['SUNSET 88', '~ static ~', 'VAPOR WAVE', 'GRID FM']);
  for (const [kind, screen, , words] of calls) if (kind === 'text') assert.ok(words.length <= cols[screen], `"${words}" fits ${screen}'s ${cols[screen]} columns`);
});

test('the Night Drive\'s road: everything that comes down it does so in perspective, and goes back to the horizon unseen', () => {
  const panel = collectionPanel('showpieces', 'night-drive');
  const journey = sceneNamed(panel, 'Journey');
  const { F, Z_FAR, Z_NEAR } = ROAD;
  const dashboardTop = named(panel, 'Dash')._children.Transform.y;
  const travellers = ['Dash1', 'Dash2', 'Dash3', 'Dash4', 'Line1', 'Line4', 'PostL1', 'PostR3', 'PalmL1', 'PalmR2'];
  for (const name of travellers) {
    const clip = journey.clips.find((c) => c.controlId === idOf(panel, name));
    assert.equal([clip.start, clip.length].join(), [0, journey.length].join(), `${name} goes the whole way`);
    const frames = clip.effect.frames;
    for (let i = 1; i < frames.length; i += 1) assert.ok(frames[i].at > frames[i - 1].at, `${name}: its frames are in order`);
    const t = named(panel, name)._children.Transform;
    // Where it is drawn: its middle, `y` below where it is a step ahead.
    const middle = (frame) => t.y + t.height / 2 + frame.y;
    let jumps = 0;
    for (let i = 1; i < frames.length; i += 1) {
      const [a, b] = [frames[i - 1], frames[i]];
      if (b.at - a.at < 0.0002) {
        // A jump back: from under the dashboard to the horizon, in a moment.
        jumps += 1;
        assert.ok(middle(a) > dashboardTop, `${name} jumps back from under the dashboard (${middle(a)})`);
        assert.ok(middle(b) < ROAD.HORIZON + F / Z_FAR + 4, `${name} jumps back to the horizon`);
      } else {
        assert.ok(middle(b) >= middle(a) - 0.5, `${name} only ever comes nearer between jumps`);
      }
      if (b.scale !== undefined) assert.ok(b.scale >= 1 / Z_FAR - 0.001 && b.scale <= 1 / Z_NEAR + 0.001, `${name}: ${b.scale}`);
    }
    assert.ok(jumps >= 4, `${name} comes down the road again and again`);
  }
});

const WORLD_NAMES = ['Galaxy', 'System', 'Planet', 'City', 'Room', 'Synth'];
/** A world's frame at `p` worlds down: the frame there, or between the two about it. */
function poseAt(frames, p) {
  const at = p / DIVE_SHAPE.LEVELS;
  const exact = frames.find((frame) => Math.abs(frame.at - at) < 1e-5);
  assert.ok(exact, `a frame at ${p} worlds down`);
  return exact;
}

test('the Deep Zoom: each world is ten times the last, about the middle, and fills the panel as the one before is ten times its size', () => {
  const panel = collectionPanel('showpieces', 'deep-zoom');
  const dive = sceneNamed(panel, 'Dive');
  const { LEVELS, STEP, DIVE, ROLL, DW, DH } = DIVE_SHAPE;
  const framesOf = (name) => {
    const clips = dive.clips.filter((clip) => clip.controlId === idOf(panel, name) && clip.target === 'Transform');
    assert.equal(clips.length, 1, `${name} has one move in the dive`);
    assert.deepEqual([clips[0].start, clips[0].length], [0, DIVE], `${name} goes the whole way down`);
    return clips[0].effect.frames;
  };
  WORLD_NAMES.forEach((name, k) => {
    const t = named(panel, name)._children.Transform;
    assert.deepEqual([t.x, t.y, t.width, t.height], [0, 0, DW, DH], `${name} is the panel's size, so it turns and grows about the middle`);
    const frames = framesOf(name);
    for (let i = 1; i < frames.length; i += 1) assert.ok(frames[i].at > frames[i - 1].at, `${name}: its frames are in order`);
    for (const frame of frames) assert.ok(frame.scale >= 0 && frame.scale <= 10, `${name}: ${frame.scale} is a scale a frame can hold`);
    const here = poseAt(frames, k);
    assert.deepEqual([here.scale, here.opacity, here.rotate], [1, 1, ROLL * (LEVELS - k)], `${name} is as drawn when the dive reaches it`);
    if (k + 1 <= LEVELS) {
      assert.equal(poseAt(frames, k + 1).scale, STEP, `${name} is ten times its size a world further down`);
      if (k < WORLD_NAMES.length - 1) {
        const next = poseAt(framesOf(WORLD_NAMES[k + 1]), k + 1);
        assert.deepEqual([next.scale, next.opacity, next.rotate], [1, 1, poseAt(frames, k + 1).rotate], `${WORLD_NAMES[k + 1]} fills the panel then, turned alike`);
        assert.equal(frames.at(-1).opacity, 0, `${name} is gone once the next fills the panel`);
      }
    }
  });
  // The last world stays, ten times its size, behind the knob.
  assert.deepEqual([framesOf('Synth').at(-1).scale, framesOf('Synth').at(-1).opacity], [STEP, 1]);
});

test('the Deep Zoom\'s knob is a point of the synth\'s world, and never covers the middle on the way down', () => {
  const panel = collectionPanel('showpieces', 'deep-zoom');
  const dive = sceneNamed(panel, 'Dive');
  const { DC, KNOB_AT, KNOB_SIZE, LEVELS } = DIVE_SHAPE;
  const t = named(panel, 'Knob')._children.Transform;
  assert.deepEqual([t.x + t.width / 2, t.y + t.height / 2, t.width], [...KNOB_AT, KNOB_SIZE]);
  const frames = dive.clips.find((clip) => clip.controlId === idOf(panel, 'Knob')).effect.frames;
  for (const frame of frames.filter((f) => f.opacity > 0)) {
    const middle = [KNOB_AT[0] + (frame.x ?? 0), KNOB_AT[1] + (frame.y ?? 0)];
    const from = Math.hypot(middle[0] - DC[0], middle[1] - DC[1]);
    // Where the synth's world puts that point: as far from the middle as the scale says.
    assert.ok(Math.abs(from - frame.scale * Math.hypot(KNOB_AT[0] - DC[0], KNOB_AT[1] - DC[1])) < 1, `at ${frame.at}: ${from}`);
    assert.ok(from > (frame.scale * KNOB_SIZE) / 2, `at ${frame.at} the middle, where a hand scrolls, is clear of it`);
  }
  assert.deepEqual([poseAt(frames, LEVELS).scale, poseAt(frames, LEVELS).rotate, poseAt(frames, LEVELS).x, poseAt(frames, LEVELS).y], [1, 0, 0, 0], 'upright and as drawn at the bottom');
  // The wheel is heard on a surface over everything but the knob, which turns with it there.
  const order = panel.controls.map((control) => control._children.Core.name);
  assert.deepEqual(order.slice(-2), ['WheelTouch', 'Knob']);
  assert.equal(named(panel, 'Knob')._children.Behavior.wheelEnabled ?? true, true);
});

test('the Deep Zoom: the wheel is the dive, the knob\'s value the answer, which lights the worlds from the synth outwards, as its script says', () => {
  const panel = collectionPanel('showpieces', 'deep-zoom');
  const dive = sceneNamed(panel, 'Dive');
  const answer = sceneNamed(panel, 'Answer');
  assert.deepEqual([dive.clock.source, dive.clock.controlId, dive.clock.span, dive.clock.follow], ['wheel', idOf(panel, 'WheelTouch'), DIVE_SHAPE.NOTCHES, 'fluid']);
  assert.deepEqual([answer.clock.source, answer.clock.controlId], ['value', idOf(panel, 'Knob')]);
  // Each world's light is its pattern, a place apart from the one the dive moves.
  const rises = [...WORLD_NAMES].reverse().map((name) => {
    const control = named(panel, name);
    const clip = answer.clips.find((c) => c.controlId === control._children.Core.id);
    assert.equal(clip.target, `Patterns.${patternNames(control)[0]}`, `${name}: the answer lights its pattern`);
    assert.equal(clip.effect.frames[0].opacity, 0, `${name} is dark with the knob at nought`);
    assert.equal(clip.effect.frames.at(-1).opacity, 1, `${name} is lit with it full`);
    return clip.effect.frames.find((frame) => frame.opacity > 0 && frame.opacity < 1)?.at ?? clip.effect.frames.findLast((frame) => frame.opacity === 0).at;
  });
  for (let i = 1; i < rises.length; i += 1) assert.ok(rises[i] > rises[i - 1], 'each lights after the one below it');
  // The screen under the knob names the furthest lit, at the same turns.
  const { calls, actions, watches } = runScript(DEEP_SCRIPT);
  assert.deepEqual(calls.at(-1), ['text', 'Answer', 2, 'TURN ME']);
  for (const action of markerActions(panel)) assert.ok(actions.has(action), `the script defines ${action}`);
  const said = (v) => { watches.get('Knob')(v); return calls.at(-1)[3]; };
  assert.equal(said(0.01), 'TURN ME');
  const first = answer.clips.find((c) => c.controlId === idOf(panel, 'Synth')).effect.frames[1].at;
  assert.equal(said(first + 0.01), 'SYNTH WAKES');
  const last = answer.clips.find((c) => c.controlId === idOf(panel, 'Galaxy')).effect.frames[1].at;
  assert.equal(said(last + 0.01), 'GALAXY ANSWERS');
  assert.equal(said(1), 'ALL OF IT');
  assert.equal(named(panel, 'Answer')._children.Display.valueSourceId, idOf(panel, 'Knob'));
  // The gauge reads full at the very bottom, where the wheel holds the scene at its end (a value clip
  // once let go of the value there: valueDrawn.test.js).
  const gauge = dive.clips.find((clip) => clip.controlId === idOf(panel, 'Depth'));
  assert.equal(gauge.start + gauge.length, dive.length);
  assert.equal(dive.length, DIVE_SHAPE.DIVE, 'no clip runs past the dive and stretches it (the ONE KNOB title\'s once did)');
  assert.equal(drawnValueFor([{ scene: dive, at: dive.length, driven: true }], idOf(panel, 'Depth'), 0).value, 1);
  assert.equal(drawnValueFor([{ scene: dive, at: dive.length / 2, driven: true }], idOf(panel, 'Depth'), 0).value, 0.5);
});

/* --- Storm --------------------------------------------------------------------------------------- */

const childrenOf = (control) => Object.values(control._children.Children?._children ?? {});
const sheetsOf = (panel) => panel.controls.filter((control) => /^Rain\d+$/.test(control._children.Core.name));

test('the Storm: as many drops as it is made with, dealt in turn to the sheets the RAIN fader lets in one after another', () => {
  for (const drops of [50, STORM_DROPS]) {
    const panel = stormPanel(drops);
    const sheets = sheetsOf(panel);
    assert.equal(sheets.length, STORM_SHAPE.SHEETS);
    const counts = sheets.map((sheet) => childrenOf(sheet).length);
    assert.equal(counts.reduce((a, b) => a + b, 0), drops, `${drops} drops in all`);
    assert.ok(Math.max(...counts) - Math.min(...counts) <= 1, 'dealt evenly');
  }
  const panel = collectionPanel('showpieces', 'storm');
  const weather = sceneNamed(panel, 'Weather');
  assert.deepEqual([weather.clock.source, weather.clock.controlId], ['value', idOf(panel, 'Rain')]);
  // Each sheet comes in after the one before it, and the first while it is still only drizzle.
  const arrivals = sheetsOf(panel).map((sheet) => {
    const clip = weather.clips.find((c) => c.controlId === sheet._children.Core.id);
    assert.equal(clip.effect.frames[0].opacity, 0, 'no rain at nought');
    assert.equal(clip.effect.frames.at(-1).opacity, 1, 'all of it at full');
    return clip.effect.frames.findLast((frame) => frame.opacity === 0).at;
  });
  assert.ok(arrivals[0] < 0.1);
  for (let i = 1; i < arrivals.length; i += 1) assert.ok(arrivals[i] > arrivals[i - 1], `sheet ${i + 1} after sheet ${i}`);
  // A sheet covers the view however far the wind leans it.
  const { x, y, w, h, lean } = STORM_SHAPE.SHEET;
  const r = (lean * Math.PI) / 180;
  const halfW = (w * Math.cos(r) - h * Math.sin(r)) / 2;
  assert.ok(x + w / 2 - halfW <= 0 && x + w / 2 + halfW >= STORM_SHAPE.SW, 'leaning, it still spans the panel');
  assert.ok(y + h / 2 - (h * Math.cos(r) - w * Math.sin(r)) / 2 <= 0 || y <= -200, 'and its top is above the view');
});

test('the Storm\'s rain falls without a seam, and each drop is the whole of its looping scene, so it loops by itself', () => {
  // Through the view and back to the top only where it is out of sight, at either end of the loop.
  const frames = fallFrames(3, 0.37, -50, 910);
  assert.equal(frames[0].y, frames.at(-1).y, 'it ends the loop where it began it');
  for (let i = 1; i < frames.length; i += 1) {
    if (frames[i].y < frames[i - 1].y) {
      assert.equal(frames[i - 1].y, 910, 'it jumps back only from the bottom');
      assert.equal(frames[i].y, -50, 'to the top');
      assert.ok(frames[i].at - frames[i - 1].at < 0.001, 'at once');
    }
  }
  assert.equal(frames.filter((frame, i) => i && frame.y < frames[i - 1].y).length, 3, 'three falls a loop');
  const panel = collectionPanel('showpieces', 'storm');
  const rain = sceneNamed(panel, 'Rain');
  assert.equal(rain.loop, true);
  assert.equal(rain.length, STORM_SHAPE.RAIN_LOOP);
  const drop = childrenOf(sheetsOf(panel)[0])[0];
  const clip = rain.clips.find((c) => c.controlId === drop._children.Core.id);
  assert.deepEqual([clip.start, clip.length], [0, rain.length]);
  const running = sceneControlOutput(rain, drop._children.Core.id, { phase: 'b', run: 'a' });
  assert.match(running.parts.get('')[0], / infinite /, 'one CSS animation for as long as it rains');
  assert.equal(sceneControlOutput(rain, drop._children.Core.id, { phase: 'a', run: 'a' }).parts.get('')[0], running.parts.get('')[0],
    'going round again leaves it as it is');
});

test('the Storm\'s wind leans the rain both ways about the still air in the middle, and the pines about their feet', () => {
  const panel = collectionPanel('showpieces', 'storm');
  const gust = sceneNamed(panel, 'Gust');
  assert.deepEqual([gust.clock.source, gust.clock.controlId], ['value', idOf(panel, 'Wind')]);
  const wind = named(panel, 'Wind')._children.Behavior;
  assert.equal(-wind.min, wind.max, 'as far one way as the other');
  for (const sheet of sheetsOf(panel)) {
    const frames = gust.clips.find((c) => c.controlId === sheet._children.Core.id).effect.frames;
    assert.deepEqual(frames.map((frame) => frame.rotate), [STORM_SHAPE.SHEET.lean, 0, -STORM_SHAPE.SHEET.lean]);
  }
  const headland = named(panel, 'Headland')._children.Transform;
  for (const name of ['Pine1', 'Pine2', 'Pine3']) {
    const t = named(panel, name)._children.Transform;
    const foot = t.y + t.height;
    const leans = gust.clips.find((c) => c.controlId === idOf(panel, name));
    assert.ok(leans, `${name} leans`);
    assert.deepEqual(leans.effect.origin, { x: 0.5, y: 1 }, `${name} bends about its foot`);
    assert.ok(foot > headland.y && foot < headland.y + headland.height / 2, `${name} stands on the headland, its foot the foot of its box`);
  }
});

test('the Storm\'s script: the pointer\'s speed over the sky is the wind, a click there lightning, and each instrument is written only when its reading changes', (t) => {
  // A heavy storm strikes by itself now and then (Math.random() < (rain - 0.65) * 0.12 a tick), and a
  // strike says FLASH on the second row: at 0.9, about one run in seventeen read FLASH where this
  // waits for DOWNPOUR (a local run on 2026-12-15, CI on 12-17). The draws are fixed here, at no strike;
  // the click's distance is the only other draw, and every distance is held below.
  const random = Math.random;
  Math.random = () => 0.5;
  t.after(() => { Math.random = random; });
  const panel = collectionPanel('showpieces', 'storm');
  let clock = 1000;
  const { calls, actions, watches, timers, listeners } = runScript(STORM_SCRIPT, () => clock);
  for (const action of markerActions(panel)) assert.ok(actions.has(action), `the script defines ${action}`);
  for (const key of ['SkyTouch.onPointerMove', 'SkyTouch.onClick']) assert.ok(listeners.has(key), key);
  // Played by name: every scene it asks for is on the panel, as is every control it moves.
  const scenes = new Set(panel.animationScenes.map((scene) => scene.name));
  const controls = new Set(panel.controls.map((control) => control._children.Core.name));
  const sweep = listeners.get('SkyTouch.onPointerMove');
  for (let i = 0; i < 6; i += 1) { sweep({ x: 100 + i * 60, y: 100 }); clock += 30; }
  const gusts = calls.filter((call) => call[0] === 'to' && call[1] === 'Wind');
  assert.ok(gusts.length && gusts.at(-1)[2] > 20, 'a fast sweep to the right blows to the right');
  const before = new Set(timers.keys());
  listeners.get('SkyTouch.onClick')({ x: 420, y: 120 });
  const struck = calls.filter((call) => call[0] === 'play');
  assert.ok(struck.length === 1 && scenes.has(struck[0][1]) && /^Strike\d$/.test(struck[0][1]));
  const moved = calls.find((call) => call[0] === 'set');
  assert.ok(controls.has(moved[1].split('.')[0]), `${moved[1]} is a bolt on the panel`);
  assert.equal(moved[2], 420 - 70, 'the bolt is centred on the click');
  // The click's own timer, not the four-a-second tick, which schedules the next one each time.
  const thunder = [...timers].filter(([id]) => !before.has(id));
  assert.equal(thunder.length, 1);
  assert.ok(thunder[0][1].ms >= 240 && thunder[0][1].ms <= 2400, 'the thunder is 0.4 to 4 km behind it');
  thunder[0][1].fn();
  assert.ok(calls.some((call) => call[0] === 'play' && call[1] === 'Thunder' && scenes.has('Thunder')), 'and thunder after it');
  for (const call of calls.filter((c) => c[0] === 'pattern')) assert.ok(controls.has(call[1]), `${call[1]} is a pattern layer on the panel`);
  // The screen's second row reports the flash and its thunder, then names the rain again.
  const row2 = () => calls.filter((call) => call[0] === 'text' && call[2] === 2).at(-1)?.[3];
  const tick = () => [...timers].filter(([, t]) => t.ms === 250).forEach(([id, t]) => { timers.delete(id); t.fn(); });
  assert.match(row2(), /^THUNDER \d\.\d KM$/);
  watches.get('Rain')(0.9);
  tick();
  assert.match(row2(), /^THUNDER/, 'for a while after it');
  clock += 4100;
  tick();
  assert.equal(row2(), 'DOWNPOUR');
  watches.get('Rain')(0);
  tick();
  assert.equal(row2(), 'CLEAR NIGHT', 'and a clear night when it has passed');
  // Every line it writes fits the screen it writes to: a four-figure pressure was cut to "1032HP".
  const cols = named(panel, 'Log')._children.Display.cols;
  const lines = calls.filter((call) => call[0] === 'text').map((call) => call[3]);
  assert.ok(lines.some((line) => /1032HPA$/.test(line)) && lines.some((line) => / 980HPA$/.test(line)));
  for (const line of [...lines, ...named(panel, 'Log')._children.Display.lines]) assert.ok(line.length <= cols, `"${line}" fits ${cols} columns`);
  // The barometer follows the fader, and is not written again for the same reading.
  const baro = () => calls.filter((call) => call[0] === 'meter' && call[1] === 'Barometer').map((call) => call[2]);
  watches.get('Rain')(0.5);
  watches.get('Rain')(0.501);
  watches.get('Rain')(1);
  assert.deepEqual(baro(), [980, 1032, 1003, 974], 'at 0.9, then nought, then a half and full');
});

test('every gradient stop in the showpieces is a colour the page can draw: an rgba() stop drew the whole gradient as nothing', () => {
  assert.equal(stopColour('rgba(255, 0, 0, 0.5)'), '#80FF0000', 'alpha first, as a fill keeps it');
  assert.equal(gradientStopCSS(stopColour('rgba(255, 0, 0, 0.5)')), '#FF000080');
  assert.equal(stopColour('rgb(1,2,3)'), '#FF010203');
  assert.equal(stopColour('#123456'), '#123456', 'one already a fill\'s, left alone');
  const walk = (controls, out = []) => {
    for (const control of controls) {
      out.push(control);
      walk(Object.values(control._children.Children?._children ?? {}), out);
    }
    return out;
  };
  for (const slug of ['reactor', 'night-drive', 'deep-zoom', 'storm']) {
    let stops = 0;
    for (const control of walk(collectionPanel('showpieces', slug).controls)) {
      const fill = control._children.Background?._children?.Fill;
      if (!fill?.gradientEnabled) continue;
      for (const stop of fill.gradient.stops) {
        stops += 1;
        assert.match(gradientStopCSS(stop.color), /^#[0-9a-f]{6}([0-9a-f]{2})?$/i, `${slug}: ${control._children.Core.name}`);
      }
    }
    if (slug !== 'deep-zoom') assert.ok(stops > 0, `${slug} has gradients`);
  }
});
