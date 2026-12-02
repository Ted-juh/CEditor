// showpieces.test.js — the Showpieces (scripts/showpiecePanels.js, written to CE/panels/Showpieces/
// by export-showcases.mjs; that the files are current and open with every clip on a control is
// showcaseCollections.test.js's). What each shows is what it says: the Reactor's scene follows its
// core's value and its script answers every marker within the core's range; the Night Drive's
// journey is a drag on the road that carries on when let go, its script turns the markers into a
// speed and a trip, and everything that comes down the road does so in perspective.

import test from 'node:test';
import assert from 'node:assert/strict';

import { collectionPanel } from '../scripts/showcaseCollections.js';
import { REACTOR_SCRIPT, NIGHT_SCRIPT, ROAD } from '../scripts/showpiecePanels.js';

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
    },
    time: { now },
  };
  const api = {
    ce,
    defineAction: (name, fn) => actions.set(name, fn),
    watch: (path, fn) => watches.set(path, fn),
    after: (ms, fn) => { nextTimer += 1; timers.set(`t${nextTimer}`, { ms, fn }); return `t${nextTimer}`; },
    stopTimer: (id) => timers.delete(id),
  };
  new Function(...Object.keys(api), source)(...Object.values(api));
  return { calls, actions, watches, timers };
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
  assert.equal(journey.clock.span, ROAD.SPAN);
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
