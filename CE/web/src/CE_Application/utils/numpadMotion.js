/**
 * numpadMotion.js — the Numpad's motion, as numbers: the Components showcase's thirty-third part
 * (docs/design/component-presets.md, The Numpad). Pure: the renderer (editor/NumpadRenderer.svelte) asks it
 * what a Demo's hand is pressing and what the pad then shows, and how a flash, a ring, a flying digit or a
 * rolling readout looks some time after; nothing here is a value sent.
 *
 *   - Keys: a key flashing as it is pressed; a ring spreading from it; the digit typed flying up to the
 *     readout.
 *   - Display: a cursor blinking after the entry while typing; the readout flashing as Enter commits (and
 *     shaking red when a value is refused); the committed value rolling in a digit at a time; a bar of
 *     where the value sits between the pad's least and most.
 *   - The Demo: a hand drawn as one typing values and Enter (type), or typing one out of range, refused,
 *     cleared and typed again (mistype), in Preview only, never a value sent, never in an exported plug-in;
 *     a key pressed by a real hand takes it over. Every press goes through the pad's own rules
 *     (`numpadPress`), so what the Demo shows is what the pad would do.
 */
import { NUMPAD_KEYS, numpadPress } from './numpadLayout.js';

export const NUMPAD_DEMOS = Object.freeze(['off', 'type', 'mistype']);
export const NUMPAD_DEMO_LABELS = Object.freeze({ off: 'Off', type: 'Type', mistype: 'Mistype' });

/** How long each thing lasts (ms). */
export const PRESS_MS = 260;
export const RING_MS = 520;
export const FLIGHT_MS = 420;
export const COMMIT_MS = 560;
export const ROLL_MS = 420;
export const SHAKE_MS = 480;
/** How long after a hand last let go before the Demo types again. */
export const DEMO_RESUME_MS = 2000;
/** The Demo's hand: a key every KEY_MS, down for DOWN_MS; a value left showing HOLD_MS before the next. */
export const KEY_MS = 340;
export const DOWN_MS = 150;
export const HOLD_MS = 1300;

/** What each Demo types: key ids, in order, round again. */
const TYPE_SCRIPT = ['6', '4', 'enter', '1', '2', 'enter', '1', '0', '0', 'enter', '7', 'enter'];
const MISTYPE_SCRIPT = ['2', '0', '0', 'enter', 'clear', '4', '2', 'enter', '9', '9', '9', 'enter', 'clear', '9', '9', 'enter'];

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const easeOut = (t) => 1 - (1 - t) ** 3;
const KEY_BY_ID = Object.fromEntries(NUMPAD_KEYS.map((k) => [k.id, k]));

/** The motion settings of a Numpad section, each a known word or false. */
export function numpadMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    pressFlash: on('pressFlash'),
    keyRipple: on('keyRipple'),
    digitFlight: on('digitFlight'),
    cursor: on('cursor'),
    commitFlash: on('commitFlash'),
    valueRoll: on('valueRoll'),
    rangeBar: on('rangeBar'),
    demo: NUMPAD_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const NUMPAD_MOTION_SWITCHES = Object.freeze(['pressFlash', 'keyRipple', 'digitFlight', 'cursor', 'commitFlash', 'valueRoll', 'rangeBar']);
/** Whether any of it is on: a pad with none of it draws as it always has. */
export function numpadMoves(motion) {
  return motion.demo !== 'off' || NUMPAD_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** The Demo's script as timed presses: `{ at, key }`, a pause after each Enter, and how long a lap takes. */
export function demoScript(demo) {
  const keys = demo === 'mistype' ? MISTYPE_SCRIPT : TYPE_SCRIPT;
  const presses = [];
  let at = 0;
  for (const id of keys) {
    presses.push({ at, key: id });
    at += id === 'enter' ? HOLD_MS : KEY_MS;
  }
  return { presses, lap: at };
}

/**
 * The Demo `t` ms in, from the pad's committed `value` under `config` (numpadConfig): the entry so far,
 * the value committed, the key held down (or ''), why the last press did nothing (or ''), and the last
 * press: `{ key, at, kind, rejected, committed }` (at in ms into the Demo).
 */
export function demoAt(t, demo, value, config) {
  const { presses, lap } = demoScript(demo);
  const ms = Math.max(0, num(t, 0));
  const laps = Math.floor(ms / lap);
  const into = ms - laps * lap;
  let pending = '';
  let committed = num(value, 0);
  let rejected = '';
  let last = null;
  // Each lap starts from what the last left committed; laps before this one only matter for that.
  if (laps > 0) for (const p of presses) { const r = numpadPress(KEY_BY_ID[p.key], pending, config); pending = r.pending; if (r.commit !== null) committed = r.commit; }
  pending = '';
  for (const p of presses) {
    if (p.at > into) break;
    const r = numpadPress(KEY_BY_ID[p.key], pending, config);
    pending = r.pending;
    rejected = r.rejected;
    if (r.commit !== null) committed = r.commit;
    last = { key: p.key, at: laps * lap + p.at, kind: KEY_BY_ID[p.key].kind, rejected: r.rejected, committed: r.commit };
  }
  const down = last && ms - last.at < DOWN_MS ? last.key : '';
  return { pending, value: committed, down, rejected, last };
}

/** Whether the Demo types: not while a real key is held, nor a while after it was let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Keys -----------------------------------------------------------------------------------------------

/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = PRESS_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** A ring from a key `age` ms after: `{ grow, a }` (grow 0..1 past the key's edge), or null once gone. */
export function ringAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= RING_MS) return null;
  const p = a / RING_MS;
  return { grow: easeOut(p), a: (1 - p) ** 1.5 };
}
/** A digit in flight `age` ms after it was typed: how far from its key to the readout (0..1), or -1 landed. */
export function flightAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= FLIGHT_MS ? -1 : easeOut(a / FLIGHT_MS);
}

// --- Display --------------------------------------------------------------------------------------------

/** Whether the cursor shows `t` ms in: on half of every 900 ms. */
export function cursorOn(t) {
  return Math.floor(Math.max(0, num(t, 0)) / 450) % 2 === 0;
}
/** How far a refused value is shaken sideways `age` ms after (px), 0 once still. */
export function shakeAt(age, reach = 4) {
  const a = num(age, -1);
  if (a < 0 || a >= SHAKE_MS) return 0;
  const p = a / SHAKE_MS;
  return reach * (1 - p) * Math.sin(p * Math.PI * 6);
}
/**
 * The readout as it rolls from `from` to `to` (strings, right-aligned), `age` ms after: each character
 * rolls in turn from the right, `{ chars: [{ now, before, f }] }` with f how far it has rolled (0..1).
 */
export function rollAt(age, from = '', to = '') {
  const width = Math.max(String(from).length, String(to).length);
  const a = String(from).padStart(width, ' ');
  const b = String(to).padStart(width, ' ');
  const chars = [];
  for (let i = 0; i < width; i += 1) {
    const order = width - 1 - i;
    const local = (num(age, ROLL_MS) - order * (ROLL_MS / Math.max(1, width) / 2)) / ROLL_MS;
    const f = a[i] === b[i] ? 1 : Math.max(0, Math.min(1, local));
    chars.push({ now: b[i], before: a[i], f: easeOut(f) });
  }
  return { chars };
}
/** Where a value sits between `min` and `max` (0..1). */
export function rangeShare(value, min, max) {
  const lo = num(min, 0);
  const hi = num(max, 127);
  return hi > lo ? Math.max(0, Math.min(1, (num(value, lo) - lo) / (hi - lo))) : 0;
}
