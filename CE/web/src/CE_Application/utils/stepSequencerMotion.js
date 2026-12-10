/**
 * stepSequencerMotion.js — the Step Sequencer's motion, as numbers: the Components showcase's
 * eleventh part (docs/design/component-presets.md, The Step Sequencer). Pure: the renderer
 * (editor/StepSequencerRenderer.svelte) asks it where the playhead is drawn, how a step that has just
 * played looks, and what the readouts say; nothing here is a note or a message.
 *
 *   - The playhead: a column, a line or rings round the cells it is on; sliding between steps
 *     (Glide), the steps just played fading behind it (Comet).
 *   - A step that plays: its lit cells flash, pop, send a ripple out or decay over the gate; its
 *     row's name lights.
 *   - The grid: the beat lines flash as a beat is reached, step one is marked as the cycle comes
 *     round and a wash sweeps across, and a cell can be drawn as tall as it is hard.
 *   - Words: the step it is on, the notes it plays thrown up, the bar and beat.
 *   - Under the hand: a step switched pops, and a run painted leaves a trail.
 *   - The Demo: the playhead walks the pattern by itself in Preview, drawn and never sent, never in
 *     an exported plug-in. Running still plays for real, and then the playhead is that run's.
 */
import { noteLabel } from './phraseLayout.js';

export const STEP_PLAYHEAD_STYLES = Object.freeze(['column', 'line', 'ring']);
export const STEP_PLAYHEAD_LABELS = Object.freeze({ column: 'Column', line: 'Line', ring: 'Rings' });
export const STEP_TRIGGERS = Object.freeze(['none', 'flash', 'pop', 'ripple', 'decay']);
export const STEP_TRIGGER_LABELS = Object.freeze({ none: 'None', flash: 'Flash', pop: 'Pop', ripple: 'Ripple', decay: 'Decay over the gate' });

/** How long each effect lasts (ms). Decay lasts the gate instead. */
export const FLASH_MS = 260;
export const POP_MS = 280;
export const RIPPLE_MS = 520;
export const ROW_LIGHT_MS = 360;
export const BEAT_FLASH_MS = 300;
export const DOWNBEAT_MS = 520;
export const SWEEP_MS = 480;
export const THROW_MS = 620;
export const EDIT_POP_MS = 300;
export const PAINT_TRAIL_MS = 650;
/** How many steps a comet's tail is. */
export const COMET_STEPS = 4;
/** The longest a glide takes, and the share of a step it may take at most. */
export const GLIDE_MS = 140;
export const GLIDE_SHARE = 0.6;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a StepSequencer section, each known word or false. */
export function stepMotionOf(cfg = {}) {
  const word = (value, list, fallback) => (list.includes(value) ? value : fallback);
  const on = (key) => cfg?.[key] === true;
  return {
    playheadStyle: word(cfg?.playheadStyle, STEP_PLAYHEAD_STYLES, 'column'),
    glide: on('glide'),
    comet: on('comet'),
    trigger: word(cfg?.trigger, STEP_TRIGGERS, 'none'),
    rowLight: on('rowLight'),
    beatFlash: on('beatFlash'),
    downbeat: on('downbeat'),
    cycleSweep: on('cycleSweep'),
    velocityHeight: on('velocityHeight'),
    stepCount: on('stepCount'),
    notesThrown: on('notesThrown'),
    barBeat: on('barBeat'),
    stepPop: on('stepPop'),
    paintTrail: on('paintTrail'),
    demo: on('demo'),
  };
}

/** Whether any of it is on: a sequencer with none of it draws as it always has. */
export function stepMotionMoves(motion) {
  return motion.playheadStyle !== 'column' || motion.trigger !== 'none'
    || ['glide', 'comet', 'rowLight', 'beatFlash', 'downbeat', 'cycleSweep', 'velocityHeight', 'stepCount',
      'notesThrown', 'barBeat', 'stepPop', 'paintTrail', 'demo'].some((key) => motion[key]);
}

// The random walk: each step 1 to n-1 places on from the last, so never the one it was just on, as
// the real run never repeats one. Drawn once per number of steps, 64 times round long, its last step
// unlike its first as it goes round again: the same walk each time it is drawn, a lookup a frame.
function hash(n) {
  let x = (Math.imul(n | 0, 2654435761) ^ 0x9e3779b9) >>> 0;
  x = Math.imul(x ^ (x >>> 15), 2246822519) >>> 0;
  return (x ^ (x >>> 13)) >>> 0;
}
const randomWalks = new Map();
function randomWalk(steps) {
  let walk = randomWalks.get(steps);
  if (walk) return walk;
  const length = 64 * steps;
  walk = new Array(length);
  let at = hash(0) % steps;
  for (let i = 0; i < length; i += 1) {
    if (i) at = (at + 1 + (hash(i) % (steps - 1))) % steps;
    walk[i] = at;
  }
  if (walk[length - 1] === walk[0]) {
    walk[length - 1] = [...Array(steps).keys()].find((v) => v !== walk[0] && v !== walk[length - 2]);
  }
  randomWalks.set(steps, walk);
  return walk;
}
function randomStep(count, steps) {
  const walk = randomWalk(steps);
  return walk[count % walk.length];
}

/**
 * Where the Demo's playhead is `t` ms after it began: `{ step, count, into }`, the step it is on,
 * how many steps it has taken, and how far through this one (0..1). It walks as the sequencer would
 * (`direction`: forward, reverse, ping-pong without repeating the ends, or random), a step every
 * `msPerStep`, from the first step (the last, in reverse).
 */
export function demoStepAt(t, steps, msPerStep, direction = 'forward') {
  const n = Math.max(1, Math.round(num(steps, 16)));
  const per = Math.max(1, num(msPerStep, 125));
  const elapsed = Math.max(0, num(t, 0));
  const count = Math.floor(elapsed / per);
  const into = (elapsed - count * per) / per;
  if (n === 1) return { step: 0, count, into };
  let step;
  if (direction === 'reverse') step = n - 1 - (count % n);
  else if (direction === 'pingpong') {
    const period = 2 * (n - 1);
    const p = count % period;
    step = p < n ? p : period - p;
  } else if (direction === 'random') step = randomStep(count, n);
  else step = count % n;
  return { step, count, into };
}

/** Whether the step after `from` is the start of a new cycle (the sequencer came round). */
export function cameRound(from, to, steps, direction = 'forward') {
  const n = Math.max(1, Math.round(num(steps, 16)));
  if (from === null || from === undefined || from < 0) return to === (direction === 'reverse' ? n - 1 : 0);
  if (direction === 'reverse') return to === n - 1 && from === 0;
  if (direction === 'pingpong') return to === 1 && from === 0;
  if (direction === 'random') return false;
  return to === 0 && from === n - 1;
}

/**
 * Where the playhead is drawn, in steps (a fraction while it glides): from `from` to `to`, `since` ms
 * after it moved, the steps `interval` ms apart. It slides only between neighbours; a jump (a wrap,
 * a random step) is drawn at once, as sliding back across the whole grid would read as going back.
 */
export function glideAt(from, to, since, interval) {
  if (from === null || from === undefined || from < 0 || Math.abs(to - from) !== 1) return to;
  const ms = Math.min(GLIDE_MS, Math.max(1, num(interval, 125)) * GLIDE_SHARE);
  return from + (to - from) * easeOut(clamp01(num(since, 0) / ms));
}

/** How bright a step played `age` ms ago is in the comet's tail (0..1), the steps `interval` apart. */
export function cometAlpha(age, interval) {
  const steps = num(age, 0) / Math.max(1, num(interval, 125));
  return steps <= 0 ? 1 : clamp01(1 - steps / COMET_STEPS);
}

/**
 * How a lit cell looks `age` ms after its step played: `{ scale, flash, ring }`, its size, a light
 * laid over it (0..1), and a ring's reach out from the cell (in steps' widths) and strength, or
 * null when the effect is over. `gate` is the note's length in ms, for Decay.
 */
export function triggerAt(kind, age, gate = 120) {
  const a = num(age, 0);
  if (a < 0) return null;
  switch (kind) {
    case 'flash': return a < FLASH_MS ? { scale: 1, flash: (1 - a / FLASH_MS) ** 2, ring: null } : null;
    case 'pop': {
      if (a >= POP_MS) return null;
      const p = a / POP_MS;
      return { scale: 1 + 0.28 * Math.sin(Math.PI * p) * (1 - p * 0.35), flash: 0, ring: null };
    }
    case 'ripple': {
      if (a >= RIPPLE_MS) return null;
      const p = a / RIPPLE_MS;
      return { scale: 1, flash: 0, ring: { reach: 0.9 * easeOut(p), alpha: (1 - p) ** 1.5 } };
    }
    case 'decay': {
      const g = Math.max(30, num(gate, 120));
      return a < g ? { scale: 1, flash: 0.75 * (1 - a / g), ring: null } : null;
    }
    default: return null;
  }
}

/** How lit a row's name is `age` ms after its row played (0..1). */
export function rowLightAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= ROW_LIGHT_MS ? 0 : 1 - a / ROW_LIGHT_MS;
}

/** How bright a beat line is `age` ms after the playhead reached its beat (0..1). */
export function beatFlashAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= BEAT_FLASH_MS ? 0 : (1 - a / BEAT_FLASH_MS) ** 2;
}

/** The step-one mark `age` ms after the cycle came round: its glow (0..1). */
export function downbeatAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= DOWNBEAT_MS ? 0 : (1 - a / DOWNBEAT_MS) ** 1.5;
}

/** The wash across the grid `age` ms after it came round: where its front is (0..1) and how strong. */
export function sweepAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= SWEEP_MS) return null;
  const p = a / SWEEP_MS;
  return { front: easeOut(p), alpha: 0.35 * (1 - p) };
}

/** A lit cell's height, as a share of the row, drawn as tall as it is hard (velocity 1..127). */
export function velocityShare(velocity) {
  return 0.25 + 0.75 * clamp01((num(velocity, 100) - 1) / 126);
}

/** A word thrown up: `{ dy, a }` `age` ms after, risen `rise` px, or null once gone. */
export function thrownAt(age, rise = 18, ms = THROW_MS) {
  const a = num(age, -1);
  if (a < 0 || a >= ms) return null;
  const p = a / ms;
  return { dy: -rise * easeOut(p), a: p < 0.55 ? 1 : 1 - (p - 0.55) / 0.45 };
}

/** The step it is on, as the readout says it: "5 / 16". */
export function stepCountText(step, steps) {
  return `${Math.round(num(step, 0)) + 1} / ${Math.max(1, Math.round(num(steps, 16)))}`;
}

/**
 * Bar, beat and step, as a DAW counts them, from 1: "3.2.4". `count` is how many steps have played
 * since it started (the bar), `step` the one it is on, `perBeat` steps to a beat (the beat lines),
 * `steps` to the pattern.
 */
export function barBeatText(count, step, perBeat, steps) {
  const n = Math.max(1, Math.round(num(steps, 16)));
  const per = Math.max(1, Math.round(num(perBeat, 4)));
  const s = Math.max(0, Math.round(num(step, 0)));
  const bar = Math.floor(Math.max(0, num(count, 0)) / n) + 1;
  return `${bar}.${Math.floor(s / per) + 1}.${(s % per) + 1}`;
}

/** A note's name for the words thrown: 36 is C2, the name the Phrase gives its rows. */
export function noteText(note) {
  return noteLabel(note);
}

/** A cell switched by hand `age` ms ago: how much bigger it is drawn (1 at rest), and its ghost's strength once switched off. */
export function editPopAt(age, on = true) {
  const a = num(age, -1);
  if (a < 0 || a >= EDIT_POP_MS) return null;
  const p = a / EDIT_POP_MS;
  return on ? { scale: 1 + 0.3 * Math.sin(Math.PI * p), ghost: 0 } : { scale: 1 - 0.4 * p, ghost: 1 - p };
}

/** How strongly a cell painted `age` ms ago is outlined in the trail (0..1). */
export function paintTrailAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= PAINT_TRAIL_MS ? 0 : (1 - a / PAINT_TRAIL_MS) ** 1.2;
}

/** The cells two patterns differ in: `{ key, on }`, on as it is now. */
export function patternChanges(before = {}, after = {}) {
  const changes = [];
  for (const key of new Set([...Object.keys(before ?? {}), ...Object.keys(after ?? {})])) {
    const was = before?.[key]?.on === true;
    const is = after?.[key]?.on === true;
    if (was !== is) changes.push({ key, on: is });
  }
  return changes;
}
