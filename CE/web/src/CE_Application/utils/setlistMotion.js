/**
 * setlistMotion.js — the Setlist's motion, as numbers: the Components showcase's twenty-ninth part
 * (docs/design/component-presets.md, The Setlist). Pure: the renderer (editor/SetlistRenderer.svelte) asks
 * it where a Demo has the setlist, where the highlight is as it slides, and how a flash, a lamp or a thrown
 * name looks some time after; nothing here is a scene recalled or a message sent.
 *
 *   - Change: the highlight sliding from the old scene to the new one; the new one flashing; its name
 *     thrown up; the header's lamp flaring.
 *   - Ahead: the scene after this one lit, pulsing, as up next; a bar of how far through the set; a dot
 *     beating at the current scene's tempo.
 *   - The Demo: the set stepped by a foot on the pedal (step), or scenes picked by a hand drawn as one
 *     reaching for a row (jump), in Preview only, never a scene recalled, never in an exported plug-in; a
 *     hand that clicks a row takes it over.
 */

export const SETLIST_DEMOS = Object.freeze(['off', 'step', 'jump']);
export const SETLIST_DEMO_LABELS = Object.freeze({ off: 'Off', step: 'Step', jump: 'Jump' });

/** How long each thing lasts (ms). */
export const SLIDE_MS = 260;
export const FLASH_MS = 420;
export const THROW_MS = 950;
export const LAMP_MS = 480;
/** How long after a hand last let go before the Demo moves the setlist again. */
export const DEMO_RESUME_MS = 2000;
/** The Step demo: the pedal pressed every STEP_MS, held PRESS_MS. */
export const STEP_MS = 2200;
export const PRESS_MS = 180;
/** The Jump demo: the hand reaches for a row REACH_MS, then it is picked, every JUMP_MS. */
export const JUMP_MS = 2000;
export const REACH_MS = 420;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Setlist section, each a known word or false. */
export function setlistMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    slide: on('slide'),
    changeFlash: on('changeFlash'),
    nameThrown: on('nameThrown'),
    changeLamp: on('changeLamp'),
    upNext: on('upNext'),
    progress: on('progress'),
    tempoPulse: on('tempoPulse'),
    demo: SETLIST_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const SETLIST_MOTION_SWITCHES = Object.freeze(['slide', 'changeFlash', 'nameThrown', 'changeLamp', 'upNext', 'progress', 'tempoPulse']);
/** Whether any of it is on: a setlist with none of it draws as it always has. */
export function setlistMoves(motion) {
  return motion.demo !== 'off' || SETLIST_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** A number in 0..1 from an integer, the same every time (a hash, not a random). */
function rng(n, salt = 0) {
  let h = (Math.imul(n | 0, 2654435761) ^ Math.imul(salt + 1, 40503)) >>> 0;
  h ^= h >>> 15; h = Math.imul(h, 2246822519) >>> 0; h ^= h >>> 13;
  return (h >>> 0) / 4294967296;
}

/** The Step demo `t` ms in, over `count` scenes from `start`: the scene, and whether the pedal is down. */
export function stepDemoAt(t, count, start = 0) {
  const n = Math.max(1, Math.round(num(count, 1)));
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / STEP_MS);
  return { index: (Math.round(num(start, 0)) + k) % n, pressed: ms - k * STEP_MS < PRESS_MS && k > 0 };
}

/**
 * The Jump demo `t` ms in, over `count` scenes from `start`: the scene, and the row the hand reaches for
 * (or -1). Each jump is to a scene that is not the one before.
 */
export function jumpDemoAt(t, count, start = 0) {
  const n = Math.max(1, Math.round(num(count, 1)));
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / JUMP_MS);
  const pick = (j) => {
    let at = Math.round(num(start, 0)) % n;
    for (let i = 1; i <= j; i += 1) at = n < 2 ? at : (at + 1 + Math.floor(rng(i, 7) * (n - 1))) % n;
    return at;
  };
  const into = ms - k * JUMP_MS;
  const reaching = into >= JUMP_MS - REACH_MS ? pick(k + 1) : -1;
  return { index: pick(k), reach: reaching };
}

/** Whether the Demo moves the setlist: not while a hand clicks a row, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Change ---------------------------------------------------------------------------------------------

/** Where the sliding highlight is `age` ms after a change, from `fromY` to `toY`. */
export function slideY(age, fromY, toY) {
  const a = num(age, SLIDE_MS);
  if (a >= SLIDE_MS || a < 0) return num(toY, 0);
  return num(fromY, 0) + (num(toY, 0) - num(fromY, 0)) * easeOut(a / SLIDE_MS);
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** A name thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 22) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.45 ? 1 : 1 - (p - 0.45) / 0.55 };
}

// --- Ahead ----------------------------------------------------------------------------------------------

/** The scene after `index` among `count`, round to the first if it wraps, or -1 at the end. */
export function nextIndex(index, count, wrap = false) {
  const n = Math.max(0, Math.round(num(count, 0)));
  const i = Math.round(num(index, 0));
  if (n < 2) return -1;
  if (i + 1 < n) return i + 1;
  return wrap ? 0 : -1;
}
/** How far through the set (0..1): the first scene a share, the last all of it. */
export function progressOf(index, count) {
  const n = Math.max(1, Math.round(num(count, 1)));
  return Math.max(0, Math.min(1, (Math.round(num(index, 0)) + 1) / n));
}
/** The up-next light's pulse `t` ms in (0..1). */
export function upNextPulse(t) {
  return 0.5 + 0.5 * Math.sin((Math.max(0, num(t, 0)) / 900) * Math.PI * 2);
}
/** A beat at `bpm`, `t` ms in: strongest on the beat, fading before the next (0..1). */
export function beatAt(t, bpm) {
  const b = num(bpm, 0);
  if (!(b > 0)) return 0;
  const phase = ((Math.max(0, num(t, 0)) * b) / 60000) % 1;
  return Math.exp(-phase * 6);
}
