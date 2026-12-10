/**
 * sceneRuntime.js — panel scenes playing on their triggers, where the panel is live: the editor's
 * Preview and the exported plug-in (the Animation Designer, step 5b; docs/design/animation-designer.md).
 *
 * The Designer poses a scene under its playhead (step 5a). Here a scene plays by itself, when what
 * it waits for happens:
 *
 *   - `panelOpen`: the panel opens — the player loads it, Preview starts (`open`);
 *   - `state`:     a control enters a state: Hover, Pressed, a state of its own; `default` is its
 *                  return to Base, when no state holds (`fire({ type: 'state', controlId, to })`);
 *   - `event`:     a gesture on a control: click, double-click, long press, flick, a wheel turn
 *                  (`fire({ type: 'event', controlId, event })`);
 *   - `beat`:      every `every` beats while the transport runs (`beat(beats)`);
 *   - `script`:    ce.anim.play(scene), in step 5c (`start(sceneId)`).
 *
 * WHAT PLAYING IS. Each clip is the CSS animation its control already plays (sceneModel.js,
 * sceneControlOutput), so the runtime only says which scenes run and in which phase: starting a
 * scene flips its phase between 'a' and 'b', which restarts every one of its animations — a trigger
 * that comes again while it plays starts it again, from the top, unless the scene says otherwise
 * (`again`, sceneFormat.js SCENE_AGAIN): it lets the play finish, or plays once more when it ends. A
 * script's ce.anim.play asks for it by name and always starts it. A looping scene starts again each
 * time its length has passed. A scene that ends is held at its last frame (`at` = its length: every
 * clip posed there and paused, so nothing keeps running), until a trigger starts it again. With
 * reduced motion on, a started scene goes straight to that last frame. These are the defaults put to
 * the owner with step 5b's questions on 2026-11-24, to be changed here if the answers differ.
 *
 * `plays()` is `[{ scene, phase, run, at, driven? }]`, `at` null while it runs (`run` flips only when it
 * is started, `phase` on every lap of a loop too); `driven` on a scene a
 * gesture drives, posed where its clock is, which a value clip holds at its very end
 * (valueDrawn.js). The timers are injected, so it is tested without a clock.
 *
 * WHICH DRAWS ON TOP. Every scene that has played stays drawn, held at its end, and where two of
 * them move the same thing of the same control the one later in `plays()` wins. A scene that has
 * played to its end draws under every scene still going (a loop, a play not yet at its end) or held
 * where a script's seek or a hand put it; within each, the one that started last is on top. Started
 * means a trigger, a script's play or seek, an effect; a scene a hand drives starts each time the
 * hand moves it, and until then lies under all the rest. A looping scene going round again keeps its
 * place. So a key lit by "a note" and darkened by "a note let go" shows whichever of the two came
 * last, however the two are ordered in the panel's list; a lamp that blinks in a loop blinks again
 * once a hover's pop on it has ended, rather than being held still by the pop's last frame; and a
 * script that holds one scene at a point while another still plays sees the one it holds.
 *
 * MARKERS (sceneFormat.js `markers`) call `onMarker(action, { scene, marker, direction })` as a
 * play passes them: a timed play at each one's moment, a clock as it moves forward past one (the
 * hand, the ease after it, a script's seek), all at once under reduced motion, as the scene jumps to
 * its end. A scene held where a seek put it calls none, and a play cut short calls none of the rest.
 * A marker set to go back too (`back`) is called as a clock moves back past it as well, with
 * `direction` 'back'; every other call says 'forward'. Rising back up the Deep Zoom's dive, the
 * script heard nothing, and could not say which world it was in.
 */

import { createClockState, clockInput, clockStep } from './sceneClock.js';
import { midiTriggerMatches } from './sceneMidi.js';

const DEFAULT_TIMERS = {
  set: (fn, ms) => setTimeout(fn, ms),
  clear: (handle) => clearTimeout(handle),
  // The clock the timers keep, for laps timed from a run's start; timers without one lap a scene's
  // length after each lap fires.
  now: () => (typeof performance !== 'undefined' ? performance.now() : Date.now()),
};
const DEFAULT_FRAMES = {
  request: (fn) => (typeof requestAnimationFrame === 'function' ? requestAnimationFrame(fn) : setTimeout(() => fn(Date.now()), 16)),
  cancel: (handle) => (typeof cancelAnimationFrame === 'function' ? cancelAnimationFrame(handle) : clearTimeout(handle)),
  now: () => (typeof performance !== 'undefined' ? performance.now() : Date.now()),
};

/** Whether a trigger is the one a scene waits for. A scene driven by a gesture waits for none. */
export function sceneWaitsFor(scene, trigger) {
  if (scene?.clock) return false;
  const wants = scene?.trigger;
  // MIDI in: the message the surface heard, `{ type: 'midi', event }` (sceneMidi.js).
  if (wants?.type === 'midi' || trigger?.type === 'midi') return wants?.type === 'midi' && trigger?.type === 'midi' && midiTriggerMatches(wants, trigger.event);
  if (!wants || !trigger || wants.type !== trigger.type) return false;
  if (wants.type === 'state') {
    return wants.controlId === trigger.controlId && String(wants.to ?? '').toLowerCase() === String(trigger.to ?? '').toLowerCase();
  }
  if (wants.type === 'event') return wants.controlId === trigger.controlId && wants.event === trigger.event;
  return wants.type === 'panelOpen';
}

/**
 * The parts of a control that clocks of one kind of input listen on ('' for the whole control):
 * kind is 'value', 'pointer', 'drag' or 'wheel', as sceneListeners names them.
 */
export function clockParts(scenes, kind, controlId) {
  const out = new Set();
  for (const scene of scenes ?? []) {
    const clock = scene?.clock;
    if (!clock || clock.controlId !== controlId) continue;
    const heard = clock.source === 'pointerX' || clock.source === 'pointerY' ? 'pointer' : clock.source;
    if (heard === kind) out.add(clock.part ?? '');
  }
  return out;
}

/**
 * The controls some scene listens to, by what it hears: `{ state, event }` for triggers, and
 * `{ value, pointer, drag, wheel }` for the gestures that drive a scene's playhead (sceneClock.js).
 */
export function sceneListeners(scenes) {
  const out = { state: new Set(), event: new Set(), value: new Set(), pointer: new Set(), drag: new Set(), wheel: new Set() };
  for (const scene of scenes ?? []) {
    const clock = scene?.clock;
    if (clock?.controlId) {
      out[clock.source === 'pointerX' || clock.source === 'pointerY' ? 'pointer' : clock.source]?.add(clock.controlId);
      continue;
    }
    const { type, controlId } = scene?.trigger ?? {};
    if ((type === 'state' || type === 'event') && controlId) out[type].add(controlId);
  }
  return out;
}

export function createSceneRuntime({ onChange = () => {}, onMarker = () => {}, timers = DEFAULT_TIMERS, frames = DEFAULT_FRAMES } = {}) {
  let scenes = [];
  let reducedMotion = false;
  const clocks = new Map();     // sceneId -> clock state, for a scene a gesture drives (sceneClock.js)
  let frameHandle = null;
  let lastFrame = null;
  const extras = new Map();     // key -> scene: one-off effects (ce.anim.effect, swap), one per place
  const plays = new Map();      // sceneId -> { phase, at, held, ended }: held, a seek's; ended, run out
  const timers_ = new Map();    // sceneId -> handle
  const markerTimers = new Map(); // sceneId -> handles: the markers of the play under way
  const beatSlots = new Map();  // sceneId -> floor(beats / every), or null while stopped
  const dones = new Map();      // sceneId -> done(completed), from a script
  const started = new Map();    // sceneId -> when it last started, as a count: what draws on top
  const queued = new Set();     // sceneIds whose trigger came again while they played: once more at the end
  let starts = 0;
  const markStarted = (id) => { starts += 1; started.set(id, starts); };

  const all = () => [...scenes, ...extras.values()];
  const sceneById = (id) => all().find((scene) => scene.id === id) ?? null;
  const sceneNamed = (idOrName) => {
    const wanted = String(idOrName ?? '');
    return sceneById(wanted) ?? scenes.find((scene) => String(scene.name).toLowerCase() === wanted.toLowerCase()) ?? null;
  };
  const stopTimer = (id) => {
    if (timers_.has(id)) { timers.clear(timers_.get(id)); timers_.delete(id); }
    for (const handle of markerTimers.get(id) ?? []) timers.clear(handle);
    markerTimers.delete(id);
  };

  // --- Markers: a moment of a scene that calls a script's action as a play passes it -----------
  /** Call a marker's action, if it has one; an action that throws does not stop the scene. */
  function callMarker(scene, marker, direction = 'forward') {
    if (!marker?.action) return;
    try { onMarker(marker.action, { scene, marker, direction }); } catch { /* the script runtime reports its own errors */ }
  }
  /** A timed play's markers, each at its moment; under reduced motion all at once, in order. */
  function scheduleMarkers(scene) {
    const markers = (scene.markers ?? []).filter((marker) => marker.action && marker.at <= scene.length);
    if (!markers.length) return;
    const fire = (marker) => () => { const current = sceneById(scene.id); if (current) callMarker(current, marker); };
    const handles = reducedMotion
      ? [timers.set(() => { for (const marker of markers) fire(marker)(); }, 0)]
      : markers.map((marker) => timers.set(fire(marker), marker.at));
    markerTimers.set(scene.id, handles);
  }
  /**
   * A clock moved from `before` to `after` (0 to 1): the markers it passed. Going forward, every one
   * from just past `before` to `after`, in time order. Going back, only those set to go back too
   * (`back`), from `before` down to just past `after`, latest first, each told 'back': a marker is
   * passed going back as the clock leaves it, so a hand that rocks across one calls it each way once.
   * The rest stay quiet going back, so an action written for the way forward is not called the
   * wrong way every time a hand rocks the scene to and fro.
   */
  function crossMarkers(scene, before, after) {
    if (!scene.markers?.length || after === before) return;
    if (after > before) {
      for (const marker of scene.markers) {
        const t = marker.at / scene.length;
        if ((t > before || (t === 0 && before === 0)) && t <= after) callMarker(scene, marker, 'forward');
      }
      return;
    }
    for (let i = scene.markers.length - 1; i >= 0; i -= 1) {
      const marker = scene.markers[i];
      if (marker.back !== true) continue;
      const t = marker.at / scene.length;
      if (t > after && t <= before) callMarker(scene, marker, 'back');
    }
  }
  /** A script's done(completed), once: true at the end, false when cut short (restarted, sought, gone). */
  const finish = (id, completed) => {
    const done = dones.get(id);
    if (!done) return;
    dones.delete(id);
    done(completed === true);
  };

  /**
   * Start a scene, or (`lap`) take a looping one round again. Either way its phase flips, which
   * restarts its animations; `run` flips only when it is started, not on a lap, so that a clip
   * that is the whole of a looping scene can loop by itself (sceneModel.js, sceneControlOutput)
   * and is not made afresh every time round. Laps are timed from the run's start, so that clip and
   * the markers stay together however late each timer fires.
   */
  function begin(scene, { lap = false } = {}) {
    const before = plays.get(scene.id);
    const phase = before?.phase === 'a' ? 'b' : 'a';
    const laps = lap ? (before?.laps ?? 0) + 1 : 0;
    const runMark = lap ? (before?.run ?? 'a') : before?.run === 'a' ? 'b' : 'a';
    const clock = typeof timers.now === 'function' ? timers.now() : null;
    const since = lap && Number.isFinite(before?.since) ? before.since : clock;
    stopTimer(scene.id);
    scheduleMarkers(scene);
    if (reducedMotion) {
      plays.set(scene.id, { phase, run: runMark, at: scene.length, ended: true });
      // At its end at once; a script waiting on it hears so after this call has returned.
      if (dones.has(scene.id)) timers_.set(scene.id, timers.set(() => { timers_.delete(scene.id); finish(scene.id, true); }, 0));
      return;
    }
    plays.set(scene.id, { phase, run: runMark, laps, since, at: null });
    const due = Number.isFinite(since) && Number.isFinite(clock) ? Math.max(0, since + (laps + 1) * scene.length - clock) : scene.length;
    timers_.set(scene.id, timers.set(() => {
      timers_.delete(scene.id);
      const current = sceneById(scene.id);
      if (!current) return;
      if (current.loop) begin(current, { lap: current.length === scene.length });
      else {
        plays.set(current.id, { ...(plays.get(current.id) ?? { phase }), at: current.length, ended: true });
        finish(current.id, true);
        // Its trigger came again while it played: once more, from the top.
        if (queued.delete(current.id)) run(current);
      }
      onChange();
    }, due));
  }

  /** Start (or start again) a scene; a script's `done` hears how this run ends. */
  function run(scene, done = null) {
    finish(scene.id, false);
    if (typeof done === 'function') dones.set(scene.id, done);
    markStarted(scene.id);
    begin(scene);
  }

  function drop(id) {
    plays.delete(id); stopTimer(id); beatSlots.delete(id); finish(id, false); clocks.delete(id); started.delete(id); queued.delete(id);
  }

  /** Its trigger came: started, by the scene's `again` when it is still playing. True when it starts now. */
  function setOff(scene) {
    const playing = plays.get(scene.id);
    const busy = !!playing && playing.at === null && !playing.held;
    if (busy && scene.again === 'finish') return false;
    if (busy && scene.again === 'queue') { queued.add(scene.id); return false; }
    queued.delete(scene.id);
    run(scene);
    return true;
  }

  const clockOf = (scene) => {
    if (!clocks.has(scene.id)) clocks.set(scene.id, createClockState());
    return clocks.get(scene.id);
  };
  /** One frame for the clocks that are still moving; the loop stops when they have all settled. */
  function frame(now) {
    frameHandle = null;
    const dt = lastFrame === null ? 16 : now - lastFrame;
    lastFrame = now;
    let moving = false;
    for (const scene of scenes) {
      if (!scene.clock || !clocks.has(scene.id)) continue;
      const state = clocks.get(scene.id);
      const before = state.shown;
      if (clockStep(state, scene.clock, dt, { reducedMotion })) moving = true;
      crossMarkers(scene, before, state.shown);
    }
    onChange();
    if (moving) frameHandle = frames.request(frame);
    else lastFrame = null;
  }
  function wake() {
    if (frameHandle === null) { lastFrame = null; frameHandle = frames.request(frame); }
  }

  return {
    /** The panel's scenes, as they are now. A scene that is gone stops; one that changed keeps playing. */
    setScenes(list) {
      scenes = Array.isArray(list) ? list.filter((scene) => scene?.id) : [];
      const ids = new Set(all().map((scene) => scene.id));
      let changed = false;
      for (const id of [...plays.keys(), ...clocks.keys()]) {
        if (!ids.has(id)) { drop(id); changed = true; }
      }
      if (changed) onChange();
    },
    setReducedMotion(flag) { reducedMotion = !!flag; },
    /** The panel opened: every scene that waits for it starts. */
    open() { return this.fire({ type: 'panelOpen' }); },
    /** Start every scene waiting for this trigger. Returns their ids. */
    fire(trigger) {
      const started = [];
      for (const scene of scenes) {
        if (!sceneWaitsFor(scene, trigger)) continue;
        if (setOff(scene)) started.push(scene.id);
      }
      if (started.length) onChange();
      return started;
    },
    /** The panel's scene of this id or name (any case), or null. */
    find: (idOrName) => sceneNamed(idOrName),
    /** Start one scene by its id or name, whatever its trigger: ce.anim.play(scene). */
    start(idOrName, { done = null } = {}) {
      const scene = sceneNamed(idOrName);
      if (!scene || scene.clock) return false;
      run(scene, done);
      onChange();
      return true;
    },
    /**
     * Hold a scene at a point of its length, 0 to 1, paused: ce.anim.seek, a script that is its own
     * clock. A run it interrupts reports done(false); it stays there until started or sought again.
     */
    seek(idOrName, position) {
      const scene = sceneNamed(idOrName);
      const where = Number(position);
      if (!scene || !Number.isFinite(where)) return false;
      if (scene.clock) {
        // A script is this scene's clock for the moment: where it says, at once.
        const state = clockOf(scene);
        const before = state.shown;
        state.target = state.shown = Math.max(0, Math.min(1, where));
        crossMarkers(scene, before, state.shown);
        state.velocity = 0; state.carry = 0;
        markStarted(scene.id);
        onChange();
        return true;
      }
      stopTimer(scene.id);
      finish(scene.id, false);
      markStarted(scene.id);
      // A CSS animation paused by its play state keeps the time it has already run, and a new delay
      // counts from there: a seek into a run, or after one, would land late by that much. So it
      // makes the animation afresh (the other phase), paused from its first moment at the point
      // sought. A seek from a hold keeps it: paused since it was made, it has run no time of its own.
      const before = plays.get(scene.id);
      const phase = !before ? 'a' : before.held ? before.phase : before.phase === 'a' ? 'b' : 'a';
      plays.set(scene.id, { phase, run: before?.run ?? 'a', at: Math.max(0, Math.min(1, where)) * scene.length, held: true });
      onChange();
      return true;
    },
    /**
     * Play a one-off scene, not the panel's: an effect on one place (ce.anim.effect) or one half of a
     * text swap. `key` is the place — a control's text, its box, a part — and a new one there replaces
     * the last, which reports done(false) if it was still going; it holds its last frame until then.
     */
    effect(key, scene, { done = null } = {}) {
      if (!key || !scene?.id) return false;
      const before = extras.get(key);
      if (before && before.id !== scene.id) drop(before.id);
      // Last in, drawn last: on a control's words only the newest text effect shows.
      extras.delete(key);
      extras.set(key, scene);
      run(scene, done);
      onChange();
      return true;
    },
    /**
     * A gesture on a control, for the scenes it drives (sceneClock.js): 'value' { normalized },
     * 'pointer' { x, y, inside }, 'press', 'drag' { dx, dy }, 'release' { vx, vy }, 'wheel' { notches }.
     * Returns the ids of the scenes it moved.
     */
    input(controlId, kind, payload = {}) {
      const moved = [];
      const part = payload?.part ?? '';
      for (const scene of scenes) {
        // A clock on one part hears only what was on that part; one on the whole control, the rest.
        if (!scene.clock || scene.clock.controlId !== controlId || (scene.clock.part ?? '') !== part) continue;
        const state = clockOf(scene);
        const before = state.shown;
        if (clockInput(state, scene.clock, kind, payload, { reducedMotion })) { moved.push(scene.id); markStarted(scene.id); }
        crossMarkers(scene, before, state.shown);
      }
      // Shown by the frame this wakes, which publishes before the next paint: publishing here too drew
      // every control on the scene twice for each move of a hand or the pointer.
      if (moved.length) wake();
      return moved;
    },
    /** The transport's position in beats while it runs, null while it does not. */
    beat(beats) {
      const started = [];
      for (const scene of scenes) {
        if (scene.trigger?.type !== 'beat') continue;
        const every = Math.max(1, Number(scene.trigger.every) || 1);
        const slot = Number.isFinite(beats) ? Math.floor(beats / every) : null;
        const before = beatSlots.get(scene.id);
        beatSlots.set(scene.id, slot);
        // On a change of slot, never on the first look: a transport already running when the panel
        // opens does not set off every beat scene at once.
        if (slot !== null && before !== undefined && before !== null && slot !== before && setOff(scene)) started.push(scene.id);
      }
      if (started.length) onChange();
      return started;
    },
    plays() {
      const out = [];
      const live = new Set();
      for (const scene of all()) {
        // A scene a gesture drives is always on show, held where its clock is: at its start until
        // the hand first moves it.
        if (scene.clock) {
          out.push({ scene, phase: 'a', at: (clocks.get(scene.id)?.shown ?? 0) * scene.length, driven: true });
          if (started.has(scene.id)) live.add(scene.id);
          continue;
        }
        const play = plays.get(scene.id);
        if (!play) continue;
        out.push({ scene, phase: play.phase, run: play.run ?? play.phase, at: play.at });
        if (!play.ended) live.add(scene.id);
      }
      // Run out under the rest, then the order they last started in; a sort keeps the panel's order
      // between equals.
      const rank = (play) => (live.has(play.scene.id) ? 1 : 0);
      return out.sort((a, b) => (rank(a) - rank(b)) || ((started.get(a.scene.id) ?? 0) - (started.get(b.scene.id) ?? 0)));
    },
    destroy() {
      if (frameHandle !== null) { frames.cancel(frameHandle); frameHandle = null; }
      clocks.clear();
      for (const id of [...timers_.keys()]) stopTimer(id);
      plays.clear();
      beatSlots.clear();
      dones.clear();
      extras.clear();
      started.clear();
    },
  };
}
