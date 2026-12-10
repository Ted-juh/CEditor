/**
 * crossfaderMotion.js — the Crossfader's motion, as numbers: the Components showcase's fourteenth part
 * (docs/design/component-presets.md, The Crossfader). Pure: the renderer
 * (editor/CrossfaderRenderer.svelte) asks it where the handle is drawn, how it looks some time after
 * something happened, and what the readout says; nothing here is a value sent.
 *
 *   - The handle: rising under the hand, a tick of light as it snaps into the centre detent, a
 *     shudder as its spring brings it to rest, ghosts of where it just was.
 *   - The blend: each end lit by its gain, a wash across the fader in the two sides' colours, a flash
 *     at an end as the handle reaches it (a cut). The gain meters are the fader's own.
 *   - Words: the blend as percentages or as each side's gain in decibels, and a side's name thrown up
 *     as the handle reaches it.
 *   - The Demo: the handle moves by itself in Preview (a sweep, cuts, a drift), drawn and never sent,
 *     never in an exported plug-in; a hand takes it over and gives it back after a pause.
 */
import { crossfaderGains } from './crossfaderLayout.js';
import { normalizeReturnBehavior, restValueFor } from './returnToRest.js';

export const XFADE_DEMOS = Object.freeze(['off', 'sweep', 'cuts', 'drift']);
export const XFADE_DEMO_LABELS = Object.freeze({ off: 'Off', sweep: 'Sweep', cuts: 'Cuts', drift: 'Drift' });
export const XFADE_READOUTS = Object.freeze(['off', 'percent', 'decibels']);
export const XFADE_READOUT_LABELS = Object.freeze({ off: 'Off', percent: 'Percent', decibels: 'Decibels' });

/** How long each thing lasts (ms). */
export const LIFT_MS = 140;
export const LIFT_SCALE = 1.18;
export const SNAP_MS = 320;
export const SETTLE_MS = 520;
export const TRAIL_MS = 380;
export const CUT_MS = 300;
export const THROW_MS = 760;
/** How long after a hand lets go before the Demo takes the handle again, and how long it takes to ease back in. */
export const DEMO_RESUME_MS = 1500;
export const DEMO_BLEND_MS = 600;
/** How near an end counts as at it (a cut), and how near the centre as in the detent. */
export const END = 0.01;
export const CENTRE = 0.002;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);

/** The motion settings of a Crossfader section, each a known word or false. */
export function crossfaderMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    lift: on('lift'),
    detentSnap: on('detentSnap'),
    settle: on('settle'),
    scratchTrail: on('scratchTrail'),
    sideGlow: on('sideGlow'),
    blendWash: on('blendWash'),
    cutFlash: on('cutFlash'),
    sideThrown: on('sideThrown'),
    readout: XFADE_READOUTS.includes(cfg?.readout) ? cfg.readout : 'off',
    demo: XFADE_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}

/** The switches, in the order the inspector lists them. */
export const XFADE_MOTION_SWITCHES = Object.freeze(['lift', 'detentSnap', 'settle', 'scratchTrail', 'sideGlow', 'blendWash', 'cutFlash', 'sideThrown']);

/** Whether any of it is on: a fader with none of it draws as it always has. */
export function crossfaderMoves(motion) {
  return motion.readout !== 'off' || motion.demo !== 'off' || XFADE_MOTION_SWITCHES.some((key) => motion[key]);
}

/** Where its spring brings it to rest, or null for a fader that stays where it is left. */
export function crossfaderRest(cfg = {}) {
  const rest = restValueFor(normalizeReturnBehavior(cfg));
  return rest === null ? null : clamp01(rest);
}

// --- The Demo --------------------------------------------------------------------------------------

/**
 * Where the Demo puts the handle `t` ms after it began (0..1), or null for none.
 *   sweep: from A to B and back, slowly, resting a moment at each end;
 *   cuts:  the transformer a DJ plays, the handle slammed between the ends in a rhythm, a beat of
 *          eighths at 112 bpm, the B side open on the off-beats;
 *   drift: a slow wander either side of the centre, never to an end.
 */
export function demoValue(kind, t) {
  const ms = Math.max(0, num(t, 0));
  if (kind === 'sweep') {
    const period = 5200;
    const p = (ms % period) / period;
    if (p < 0.08) return 0;
    if (p < 0.5) return easeInOut((p - 0.08) / 0.42);
    if (p < 0.58) return 1;
    return 1 - easeInOut((p - 0.58) / 0.42);
  }
  if (kind === 'cuts') {
    const eighth = 60000 / 112 / 2;
    // Two bars: open on these eighths, closed on the rest; each cut slides in 18 ms, as a hand's does.
    const OPEN = [1, 3, 4, 6, 7, 9, 11, 12, 14, 15];
    const at = ms % (16 * eighth);
    const step = Math.floor(at / eighth);
    const into = at - step * eighth;
    const open = OPEN.includes(step) ? 1 : 0;
    const was = OPEN.includes((step + 15) % 16) ? 1 : 0;
    return open === was ? open : was + (open - was) * clamp01(into / 18);
  }
  if (kind === 'drift') {
    const s = ms / 1000;
    return 0.5 + 0.26 * Math.sin(s * 0.9) * (0.7 + 0.3 * Math.sin(s * 0.37 + 1.1));
  }
  return null;
}

/**
 * The Demo's value as drawn `now` ms (`since` it began): null while a hand holds the handle and for a
 * while after it lets go (`releasedAt`), then eased back in from where the handle is (`from`).
 */
export function demoShown(kind, now, since, { held = false, releasedAt = -1, from = 0.5 } = {}) {
  const path = demoValue(kind, num(now, 0) - num(since, 0));
  if (path === null || held) return null;
  const after = num(now, 0) - num(releasedAt, -1);
  if (releasedAt >= 0 && after < DEMO_RESUME_MS) return null;
  if (releasedAt >= 0 && after < DEMO_RESUME_MS + DEMO_BLEND_MS) {
    const k = easeInOut((after - DEMO_RESUME_MS) / DEMO_BLEND_MS);
    return num(from, 0.5) + (path - num(from, 0.5)) * k;
  }
  return path;
}

// --- What happened, by time ---------------------------------------------------------------------------

/** How big the handle is drawn `age` ms after the hand took it (`held`) or let it go. */
export function liftScale(age, held) {
  const p = clamp01(num(age, LIFT_MS) / LIFT_MS);
  const e = 1 - (1 - p) ** 3;
  return held ? 1 + (LIFT_SCALE - 1) * e : LIFT_SCALE - (LIFT_SCALE - 1) * e;
}

/**
 * Whether moving from `from` to `to` brought the handle into the centre or across it, from outside:
 * a hand's drag snaps onto it through the detent, a Demo or a spring sweeps through it.
 */
export function snappedIn(from, to) {
  if (from === null || from === undefined) return false;
  const was = num(from, 0.5) - 0.5;
  const is = num(to, 0.5) - 0.5;
  if (Math.abs(was) <= CENTRE) return false;
  return Math.abs(is) <= CENTRE || Math.sign(was) !== Math.sign(is);
}

/** The detent's tick of light `age` ms after the handle snapped in (0..1). */
export function snapAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= SNAP_MS ? 0 : (1 - a / SNAP_MS) ** 1.5;
}

/** How far the handle is drawn off its rest `age` ms after it arrived there (px), or null once still. */
export function settleOffset(age, amplitude = 4) {
  const a = num(age, -1);
  if (a < 0 || a >= SETTLE_MS) return null;
  const p = a / SETTLE_MS;
  return amplitude * Math.sin(p * Math.PI * 5) * (1 - p) ** 2;
}

/** How far apart the ghosts that fill a fast move are, along the track (0..1). */
export const TRAIL_STEP = 0.07;
/** The most ghosts drawn at once. */
export const TRAIL_MAX = 18;

/**
 * Ghosts of where the handle was: `{ v, a, fill }` from samples `{ v, t }` in the last TRAIL_MS, a
 * faint one each 30 ms, newest first and not where it is now. A move faster than a frame can follow
 * (a cut is 18 ms end to end) leaves its path filled in, a ghost each TRAIL_STEP along it (`fill`),
 * so a scratch reads as a streak and not as two handles.
 */
export function trailOf(samples = [], now = 0) {
  const kept = [];
  let lastT = Infinity;
  let lastV = null;
  for (let i = samples.length - 1; i >= 0; i -= 1) {
    const s = samples[i];
    const age = num(now, 0) - s.t;
    if (age < 0 || age >= TRAIL_MS) continue;
    // Thinned to one each 30 ms, but never the start of a jump: that is where the streak comes from.
    if (lastT - s.t < 30 && Math.abs(s.v - lastV) < TRAIL_STEP) continue;
    lastT = s.t;
    lastV = s.v;
    kept.push({ v: s.v, a: 0.5 * (1 - age / TRAIL_MS) });
  }
  const out = [];
  for (let i = 1; i < kept.length && out.length < TRAIL_MAX; i += 1) {
    const newer = kept[i - 1];
    const older = kept[i];
    const gap = newer.v - older.v;
    const steps = Math.floor(Math.abs(gap) / TRAIL_STEP);
    for (let k = 1; k <= steps && out.length < TRAIL_MAX; k += 1) out.push({ v: newer.v - Math.sign(gap) * k * TRAIL_STEP, a: older.a * 0.7, fill: true });
    if (out.length < TRAIL_MAX) out.push({ ...older, fill: false });
  }
  return out;
}

/** Which end the handle has just reached, moving from `from` to `to`: 'a', 'b' or ''. */
export function reachedEnd(from, to) {
  if (from === null || from === undefined) return '';
  if (num(to, 0.5) <= END && num(from, 0.5) > END) return 'a';
  if (num(to, 0.5) >= 1 - END && num(from, 0.5) < 1 - END) return 'b';
  return '';
}

/** The flash at an end `age` ms after the handle reached it (0..1). */
export function cutAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= CUT_MS ? 0 : (1 - a / CUT_MS) ** 2;
}

/** A word thrown up: `{ dy, a }` `age` ms after, risen `rise` px, or null once gone. */
export function thrownAt(age, rise = 18) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * (1 - (1 - p) ** 3), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}

// --- Words -------------------------------------------------------------------------------------------

/** A gain (0..1) in decibels as a readout says it: "0.0 dB", "−3.0 dB", "−∞ dB". */
export function decibelText(gain) {
  const g = num(gain, 0);
  if (g <= 0.0001) return '−∞ dB';
  const db = 20 * Math.log10(Math.min(1, g));
  const r = Math.round(db * 10) / 10;
  return `${r === 0 ? '0.0' : `−${Math.abs(r).toFixed(1)}`} dB`;
}

/** The readout's words for a mix: "A 70 · B 30", or each side's gain under the law, "A −3.0 dB · B −3.0 dB". */
export function readoutText(unit, mix, { law = 'equalPower', labelA = 'A', labelB = 'B' } = {}) {
  const m = clamp01(num(mix, 0.5));
  if (unit === 'percent') {
    const b = Math.round(m * 100);
    return `${labelA} ${100 - b} · ${labelB} ${b}`;
  }
  if (unit === 'decibels') {
    const { a, b } = crossfaderGains(m, law);
    return `${labelA} ${decibelText(a)} · ${labelB} ${decibelText(b)}`;
  }
  return '';
}
