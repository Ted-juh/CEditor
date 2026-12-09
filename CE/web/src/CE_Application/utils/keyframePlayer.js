/**
 * keyframePlayer.js — plays a control's keyframe animations, in the editor's preview and in the
 * exported player alike.
 *
 * One player per mounted control (`CanvasControl.svelte` syncs it from an effect and disposes it
 * on unmount). Each sync hands over the control, its active states and its normalised value; the
 * player compares them with the last sync and acts on the difference:
 *
 *   - a `stateChange` trigger that fires (keyframeModel.triggerFires) restarts its timeline;
 *   - while the state that fired it is still active, the last frame holds (`hold`, the default);
 *     when that state leaves, the overlay clears and the control is its static self again;
 *   - a trigger on `*` plays through and clears at the end, unless `loop` keeps it going;
 *   - a `valueChange` trigger does not play at all: the timeline's position FOLLOWS the value, so
 *     a knob at 0.3 shows the pose at 30% of the axis. A sequence scrubbed by a value.
 *
 * Fired again while it plays, a sequence starts over, lets the run finish, carries on from the pose
 * it has reached, or plays once more when it ends: its `again`. When the state that started it ends
 * it stops at once, plays to the end of the round it is in, plays backwards to its start, or glides
 * back to the control's own values: its `release` (utils/animationFollowUps.js). A release is driven
 * here a frame at a time (`drive`), seeking the timeline, so it can run either way from wherever it is.
 *
 * Every frame anime.js updates the tweened object, the overlays of all running animations on the
 * control are merged (later-defined wins), and the merge is written to `stores/keyframeOverlays.js`,
 * from which the resolver applies it. Nothing here touches the document.
 *
 * anime.js is loaded the first time any control needs it, through `animeTimeline.js` so only its
 * timeline is bundled. The import is dynamic so the player chunk every exported plug-in carries
 * does not grow for panels with no keyframe animation.
 */
import { setKeyframeOverlay } from '../stores/keyframeOverlays.js';
import { noteAnimationsFired } from '../stores/animationActivity.js';
import { buildKeyframeTimeline, keyframeAnimations, keyframesDuration, normalizeKeyframes, triggerFires, triggerHeld } from './keyframeModel.js';
import { baseValueAt } from './animationModel.js';
import { statesInPrecedence } from './interactionRuntime.js';
import { GLIDE_EASING, readAgain, readRelease, readReleaseMs } from './animationFollowUps.js';

let animeModule = null;
let animePromise = null;

/** The anime.js module, loaded once. Tests can pass their own through `useAnime`. */
export function loadAnime() {
  if (animeModule) return Promise.resolve(animeModule);
  animePromise ??= import('./animeTimeline.js').then((mod) => { animeModule = mod; return mod; });
  return animePromise;
}

/** Hand the player an already-loaded anime (tests, or a host that bundled it). */
export function useAnime(mod) {
  animeModule = mod;
  animePromise = mod ? Promise.resolve(mod) : null;
}

// The clock a release is driven by: a frame at a time. Tests hand their own (useFrames).
const DEFAULT_FRAMES = {
  request: (fn) => (typeof requestAnimationFrame === 'function' ? requestAnimationFrame(fn) : setTimeout(fn, 16)),
  cancel: (handle) => (typeof cancelAnimationFrame === 'function' ? cancelAnimationFrame(handle) : clearTimeout(handle)),
  now: () => (typeof performance !== 'undefined' ? performance.now() : Date.now()),
};
let frames = DEFAULT_FRAMES;

/** Drive releases from another clock (tests), or from the frame clock again with null. */
export function useFrames(clock) {
  frames = clock ?? DEFAULT_FRAMES;
}

/** Run `step(k)` from k = 0 to 1 over `ms`, a frame at a time, then `done()`. Returns a stop function. */
function drive(ms, step, done) {
  const start = frames.now();
  let live = true;
  let handle = null;
  const tick = () => {
    if (!live) return;
    const k = ms > 0 ? Math.min(1, (frames.now() - start) / ms) : 1;
    step(k);
    if (k >= 1) { live = false; done(); return; }
    handle = frames.request(tick);
  };
  tick();
  return () => {
    live = false;
    if (handle !== null) frames.cancel(handle);
  };
}

const players = new Map(); // controlId → player
const scrubs = new Map();  // controlId → { name, key, built, overlay }

// Who posed last. The tab's playhead and a running animation can both hold a pose for the same
// animation, and the one that moved most recently is the one to show: the playhead while it is
// being dragged, the animation while it plays. Each stamps itself here when it moves.
let moves = 0;
const sameList = (a = [], b = []) => a.length === b.length && a.every((v, i) => v === b[i]);
const defKey = (animation) => JSON.stringify(animation);

function publish(player) {
  const merged = {};
  let any = false;
  for (const run of player.runs.values()) {
    if (!run.overlay) continue;
    Object.assign(merged, run.overlay);
    any = true;
  }
  // The playhead's pose goes on top of everything — except its own animation playing, or
  // following a value that has just changed. It used to cover that too, so the tab's stage could
  // perform the trigger of the sequence it had open and show nothing move.
  const scrub = scrubs.get(player.controlId);
  const own = scrub ? player.runs.get(scrub.name) : null;
  if (scrub?.overlay && !(own?.overlay && (own.at ?? 0) > (scrub.at ?? 0))) { Object.assign(merged, scrub.overlay); any = true; }
  setKeyframeOverlay(player.controlId, any ? merged : null);
}

function stopRun(player, name) {
  const run = player.runs.get(name);
  if (!run) return;
  run.built?.timeline?.pause();
  run.releasing?.();
  player.runs.delete(name);
}

/**
 * The sequence carried on from `from` (a pose, as the overlay holds it): each track it has a value for
 * starts there and goes on to its keyframes after the first, as they were.
 */
function carriedSequence(animation, from) {
  return {
    ...animation,
    targets: (animation.targets ?? []).map((target) => {
      const path = String(target?.path ?? '').trim();
      if (!path || from?.[path] === undefined) return target;
      const rest = normalizeKeyframes(target).filter((keyframe) => keyframe.time > 0);
      return { ...target, keyframes: [{ time: 0, value: from[path] }, ...rest] };
    }),
  };
}

function startRun(player, name, animation, { from = null } = {}) {
  stopRun(player, name);
  // The Animation tab's lamp: a sequence that caught a change says so, as a transition does.
  noteAnimationsFired(player.controlId, [name]);
  // `done`: through, and holding its last frame. `queued`: fired again while it played, to play once
  // more at the end. `releasing`: its state has ended and a release is driving it (stops it).
  const run = { name, key: defKey(animation), built: null, overlay: null, pending: true, done: false, queued: false, releasing: null };
  player.runs.set(name, run);
  const played = from ? carriedSequence(animation, from) : animation;
  loadAnime().then((anime) => {
    if (player.disposed || player.runs.get(name) !== run) return;
    run.built = buildKeyframeTimeline(anime, played, {
      loop: animation.loop === true,
      onUpdate: () => { if (!run.releasing) { run.overlay = run.built.overlay(); run.at = ++moves; publish(player); } },
      onComplete: () => {
        if (run.releasing || player.runs.get(name) !== run) return;
        // Fired again while it played: once more, from the top.
        if (run.queued) { startRun(player, name, animation); return; }
        // Through, and either held on its last frame or gone.
        if (animation.hold !== false && triggerHeld(animation, player.states)) { run.done = true; return; }
        run.overlay = null;
        player.runs.delete(name);
        publish(player);
      },
    });
    run.pending = false;
    run.built.timeline.restart();
  });
}

/** Its trigger fired: started, or not, by its `again`. */
function fireRun(player, name, animation) {
  const run = player.runs.get(name);
  const again = readAgain(animation);
  // A release is not the sequence playing: fired again, it starts, from the pose the release has
  // reached when it carries on, so going back into the state never jumps.
  const playing = run && !run.follow && !run.done && !run.releasing;
  if (!playing || again === 'restart') {
    startRun(player, name, animation, again === 'carry' && run?.releasing && run.overlay ? { from: run.overlay } : {});
    return;
  }
  if (again === 'finish') return;
  if (again === 'queue') { run.queued = true; return; }
  startRun(player, name, animation, run.overlay ? { from: run.overlay } : {});
}

/**
 * Where a track rests once the overlay lets go of it: the control's own value, with the patches of
 * the states it is still in laid over it, in the order the runtime lays them (statesInPrecedence), so
 * a glide out of Pressed while still hovered lands on Hover's value, not under it.
 */
function restValueAt(control, path, activeStates) {
  let value = baseValueAt(control, path);
  const active = new Set((activeStates ?? []).map((state) => String(state).trim().toLowerCase()).filter(Boolean));
  if (!active.size) return value;
  const [head, part, ...inner] = path.split('.');
  const onPart = head === 'Parts' && part;
  const key = onPart ? inner.join('.') : path;
  for (const [stateName, state] of statesInPrecedence(control?._children?.States)) {
    if (!active.has(String(stateName).trim().toLowerCase())) continue;
    const patches = onPart ? state?.patches?.parts?.[part] : state?.patches?.component;
    const patched = patches?.[key];
    if (patched !== undefined && patched !== null && typeof patched !== 'object') value = patched;
  }
  return value;
}

/** Its state has ended: stopped, or played out to the end, back to the start, or glided to rest, by its `release`. */
function releaseRun(player, name, animation, control) {
  const run = player.runs.get(name);
  const release = readRelease(animation);
  const built = run?.built;
  if (release === 'stop' || !built || run.releasing || !animeModule) {
    stopRun(player, name);
    publish(player);
    return;
  }
  run.queued = false;
  const finish = () => {
    if (player.runs.get(name) === run) player.runs.delete(name);
    publish(player);
  };
  const at = Math.max(0, Math.min(built.duration, Number(built.values._t) || 0));
  built.timeline.pause();
  if (release === 'round' || release === 'reverse') {
    // On along its own timeline to the end, or back along it to the start, at the speed it plays.
    const to = release === 'round' ? built.duration : 0;
    const span = Math.abs(to - at);
    if (span < 1) { stopRun(player, name); publish(player); return; }
    run.releasing = drive(span, (k) => {
      built.timeline.seek(at + (to - at) * k, true);
      run.overlay = built.overlay();
      run.at = ++moves;
      publish(player);
    }, finish);
    return;
  }
  // Glide back: each track from where it is to the control's own value. One with no value of its own
  // to rest at keeps its pose and lets go at the end.
  const ms = readReleaseMs(animation);
  const from = run.overlay ?? built.overlay();
  const targets = [];
  for (const track of built.tracks) {
    const value = from[track.path];
    if (value === undefined) continue;
    const target = (animation.targets ?? []).find((candidate) => String(candidate?.path ?? '').trim() === track.path) ?? { path: track.path };
    const rest = restValueAt(control, track.path, player.states);
    targets.push({
      ...target,
      keyframes: rest === undefined ? [{ time: 0, value }] : [{ time: 0, value }, { time: ms, value: rest, easing: GLIDE_EASING }],
    });
  }
  const glide = buildKeyframeTimeline(animeModule, { kind: 'sequence', duration: ms, targets });
  run.releasing = drive(ms, (k) => {
    glide.timeline.seek(ms * k, true);
    run.overlay = glide.overlay();
    run.at = ++moves;
    publish(player);
  }, finish);
}

function followValue(player, name, animation, value) {
  let run = player.runs.get(name);
  const key = defKey(animation);
  if (!run || run.key !== key) {
    // A rebuild (first sight, or the definition edited) is not the value moving: it keeps the
    // stamp the run had, so an edit in the tab does not take the pose from the playhead.
    const at = run?.at ?? 0;
    stopRun(player, name);
    run = { name, key, built: null, overlay: null, pending: true, follow: true, at };
    player.runs.set(name, run);
    loadAnime().then((anime) => {
      if (player.disposed || player.runs.get(name) !== run) return;
      run.built = buildKeyframeTimeline(anime, animation);
      run.pending = false;
      seekRun(player, run, player.value);
    });
    return;
  }
  run.at = ++moves;
  if (run.built) seekRun(player, run, value);
}

function seekRun(player, run, value) {
  const v = Math.max(0, Math.min(1, Number(value) || 0));
  run.built.timeline.seek(v * run.built.duration);
  run.overlay = run.built.overlay();
  publish(player);
}

/**
 * Bring a control's player up to date. Called whenever the control, its active states or its
 * value change; cheap when nothing relevant did.
 */
export function syncKeyframePlayer(controlId, control, { activeStates = [], valueNormalized = null, enabled = true, owner = null } = {}) {
  const id = String(controlId ?? '');
  if (!id) return;
  const defs = keyframeAnimations(control);
  let player = players.get(id);
  if (!defs.length) {
    if (player) disposeKeyframePlayer(id);
    return;
  }
  if (player && owner) player.owners.add(owner);
  if (!player) {
    // First sight of the control: remember where it is, fire nothing. A control that mounts in
    // the hover state is not being hovered INTO.
    player = { controlId: id, states: [...activeStates], value: valueNormalized, runs: new Map(), disposed: false, owners: new Set(owner ? [owner] : []) };
    players.set(id, player);
    if (enabled) {
      for (const [name, animation] of defs) {
        if (String(animation?.trigger?.type) === 'valueChange') followValue(player, name, animation, valueNormalized);
      }
    }
    return;
  }

  const prevStates = player.states;
  const prevValue = player.value;
  player.states = [...activeStates];
  player.value = valueNormalized;

  if (!enabled) {
    for (const name of [...player.runs.keys()]) stopRun(player, name);
    publish(player);
    return;
  }

  const live = new Set(defs.map(([name]) => name));
  for (const name of [...player.runs.keys()]) {
    if (!live.has(name)) { stopRun(player, name); publish(player); }
  }

  for (const [name, animation] of defs) {
    const trigger = String(animation?.trigger?.type ?? 'stateChange');
    const run = player.runs.get(name);
    if (trigger === 'valueChange') {
      if (!run || run.key !== defKey(animation) || prevValue !== valueNormalized) followValue(player, name, animation, valueNormalized);
      continue;
    }
    if (run && run.key !== defKey(animation)) {
      // Edited while running: stop, and let the next trigger play the new definition.
      stopRun(player, name);
      publish(player);
    }
    if (!sameList(prevStates, activeStates) && triggerFires(animation, prevStates, activeStates)) {
      fireRun(player, name, animation);
      continue;
    }
    const held = player.runs.get(name);
    if (held && !held.follow && triggerHeld(animation, prevStates) && !triggerHeld(animation, activeStates)) {
      // The state that fired it has left: the pose goes with it, at once or by its release.
      releaseRun(player, name, animation, control);
    }
  }
}

/**
 * Forget a control: stop everything it was running.
 *
 * One control can be drawn twice under one id — on the canvas and on the Animation tab's stage —
 * and both feed the one player. `owner` is whatever a drawing passed to syncKeyframePlayer: when
 * it goes and another is still there, the player stays. Without an owner the player goes whoever
 * is left, as it always did.
 *
 * The tab's playhead pose is not the player's to take: it stays until the tab clears it
 * (clearKeyframeScrub). Closing the stage used to take it off the canvas, playhead unmoved.
 */
export function disposeKeyframePlayer(controlId, owner = null) {
  const id = String(controlId ?? '');
  const player = players.get(id);
  if (player && owner) {
    player.owners.delete(owner);
    if (player.owners.size) return;
  }
  if (player) {
    player.disposed = true;
    for (const name of [...player.runs.keys()]) stopRun(player, name);
    players.delete(id);
  }
  setKeyframeOverlay(id, scrubs.get(id)?.overlay ?? null);
}

// --- The Animation tab's playhead -----------------------------------------------------------------

/**
 * Pose a control at one time of one animation, on the canvas, in any view. The tab calls this as
 * the playhead moves; `clearKeyframeScrub` when it leaves the animation.
 */
export function scrubKeyframes(controlId, name, animation, time) {
  const id = String(controlId ?? '');
  if (!id || !animation) return;
  let scrub = scrubs.get(id);
  const key = `${name}:${defKey(animation)}`;
  if (!scrub || scrub.key !== key) {
    scrub = { name, key, built: null, overlay: null, time };
    scrubs.set(id, scrub);
    loadAnime().then((anime) => {
      if (scrubs.get(id) !== scrub) return;
      scrub.built = buildKeyframeTimeline(anime, animation);
      seekScrub(id, scrub, scrub.time);
    });
    return;
  }
  scrub.time = time;
  if (scrub.built) seekScrub(id, scrub, time);
}

function seekScrub(id, scrub, time) {
  scrub.built.timeline.seek(Math.max(0, Math.min(scrub.built.duration, Number(time) || 0)));
  scrub.overlay = scrub.built.overlay();
  scrub.at = ++moves;
  const player = players.get(id);
  if (player) publish(player);
  else setKeyframeOverlay(id, scrub.overlay);
}

export function clearKeyframeScrub(controlId) {
  const id = String(controlId ?? '');
  if (!scrubs.has(id)) return;
  scrubs.delete(id);
  const player = players.get(id);
  if (player) publish(player);
  else setKeyframeOverlay(id, null);
}

/**
 * Play one animation on the canvas from the tab, through its full length, reporting the time so
 * the playhead can follow. Returns a stop function. Looping animations play until stopped.
 */
export function playKeyframesPreview(controlId, name, animation, { ontime = null, ondone = null } = {}) {
  const id = String(controlId ?? '');
  let stopped = false;
  let built = null;
  loadAnime().then((anime) => {
    if (stopped) return;
    built = buildKeyframeTimeline(anime, animation, {
      loop: animation.loop === true,
      onUpdate: (values) => {
        if (stopped) return;
        const scrub = { name, key: 'preview', built, overlay: built.overlay(), time: values._t, at: ++moves };
        scrubs.set(id, scrub);
        const player = players.get(id);
        if (player) publish(player); else setKeyframeOverlay(id, scrub.overlay);
        ontime?.(values._t);
      },
      onComplete: () => { if (!stopped) { stopped = true; ondone?.(); } },
    });
    built.timeline.restart();
  });
  return () => {
    if (stopped && !built) return;
    stopped = true;
    built?.timeline?.pause();
  };
}

/** How long one animation runs, for the tab's readout. */
export const keyframesLength = keyframesDuration;

/** Test hook: the live player for a control, or null. */
export function keyframePlayerFor(controlId) {
  return players.get(String(controlId ?? '')) ?? null;
}
