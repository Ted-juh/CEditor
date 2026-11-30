/**
 * transportMotion.js — the Transport's motion, as numbers: the Components showcase's seventeenth part
 * (docs/design/component-presets.md, The Transport). Pure: the renderer
 * (editor/TransportRenderer.svelte) asks it where a Demo's clock is, how the face looks on a beat, and
 * what the words say; nothing here starts, stops or moves the panel's real clock.
 *
 *   - The beat: the face flashing (harder on the downbeat), a lamp for each beat of the bar, a
 *     metronome's needle swinging from beat to beat, a ring from the play button as a bar begins.
 *   - The position: the bar number rolling over, a line filling through the bar, where it is in its
 *     loop, the count-in's numbers thrown up.
 *   - The tempo: the BPM pulsing on the beat, the off-beats drawn as late as the swing plays them.
 *   - The Demo: a clock drawn running by itself in Preview (with a count-in, or without), at the
 *     transport's own tempo and through its own loop, never the real clock, never in an exported
 *     plug-in; pressing Play runs the real one in its place.
 */
export const TRANSPORT_DEMOS = Object.freeze(['off', 'run', 'countin']);
export const TRANSPORT_DEMO_LABELS = Object.freeze({ off: 'Off', run: 'Run', countin: 'Count-in and run' });

/** How long each thing lasts (ms, or a share of a beat). */
export const FLASH_SHARE = 0.25;
export const RING_MS = 520;
export const ROLL_MS = 240;
export const PULSE_SHARE = 0.3;
export const THROW_MS = 700;
/** How far the pendulum swings either way (degrees). */
export const SWING_DEG = 28;
/** How long after the real clock stops before the Demo runs again. */
export const DEMO_RESUME_MS = 2000;
/** The Demo with a count-in runs this many bars, then counts in again. */
export const DEMO_BARS = 8;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Transport section, each a known word or false. */
export function transportMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    beatFlash: on('beatFlash'),
    beatLamps: on('beatLamps'),
    pendulum: on('pendulum'),
    downbeatRing: on('downbeatRing'),
    barOdometer: on('barOdometer'),
    barProgress: on('barProgress'),
    loopSweep: on('loopSweep'),
    countInThrown: on('countInThrown'),
    tempoPulse: on('tempoPulse'),
    swingLean: on('swingLean'),
    demo: TRANSPORT_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const TRANSPORT_MOTION_SWITCHES = Object.freeze(['beatFlash', 'beatLamps', 'pendulum', 'downbeatRing', 'barOdometer', 'barProgress',
  'loopSweep', 'countInThrown', 'tempoPulse', 'swingLean']);
/** Whether any of it is on: a transport with none of it draws as it always has. */
export function transportMoves(motion) {
  return motion.demo !== 'off' || TRANSPORT_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo --------------------------------------------------------------------------------------

/**
 * The Demo's clock `t` ms after it began: `{ running, countingIn, beats, countLeft }`, as the real
 * clock's state reads. At `bpm`, `perBar` beats a bar; `countInBars` of count-in first for 'countin'
 * (a bar where the transport has none), then DEMO_BARS bars, then round again. Folded into `loop`
 * (`{ startBeats, lengthBeats }`) where it is given, as the real clock folds.
 */
export function demoClockAt(kind, t, { bpm = 120, perBar = 4, countInBars = 0, loop = null } = {}) {
  const beatMs = 60000 / Math.max(1, num(bpm, 120));
  const elapsed = Math.max(0, num(t, 0)) / beatMs;
  const fold = (beats) => {
    if (!loop || !(loop.lengthBeats > 0)) return beats;
    if (beats < loop.startBeats + loop.lengthBeats) return beats;
    return loop.startBeats + ((beats - loop.startBeats) % loop.lengthBeats);
  };
  if (kind === 'run') return { running: true, countingIn: false, beats: fold(elapsed), countLeft: 0 };
  if (kind === 'countin') {
    const countIn = Math.max(1, Math.round(num(countInBars, 0)) || 1) * perBar;
    const lap = countIn + DEMO_BARS * perBar;
    const at = elapsed % lap;
    if (at < countIn) return { running: false, countingIn: true, beats: 0, countLeft: countIn - at };
    return { running: true, countingIn: false, beats: fold(at - countIn), countLeft: 0 };
  }
  return null;
}

/** Whether the Demo runs: not while the real clock runs or counts in, nor for a while after it stopped. */
export function demoRuns(now, stoppedAt, realBusy = false) {
  if (realBusy) return false;
  return !(num(stoppedAt, -1) >= 0 && num(now, 0) - stoppedAt < DEMO_RESUME_MS);
}

// --- The beat -------------------------------------------------------------------------------------------

/** How far through its beat the clock is (0..1). */
export const beatPhase = (beats) => { const b = Math.max(0, num(beats, 0)); return b - Math.floor(b); };
/** Which beat of the bar it is on (0 is the downbeat). */
export const beatOfBar = (beats, perBar = 4) => Math.floor(Math.max(0, num(beats, 0))) % Math.max(1, Math.round(num(perBar, 4)));
/** Which bar it is in (0 is the first). */
export const barOf = (beats, perBar = 4) => Math.floor(Math.max(0, num(beats, 0)) / Math.max(1, Math.round(num(perBar, 4))));

/** The face's flash on the beat (0..1), harder on the downbeat. */
export function flashAt(beats, perBar = 4) {
  const p = beatPhase(beats);
  if (p >= FLASH_SHARE) return 0;
  const f = (1 - p / FLASH_SHARE) ** 2;
  return beatOfBar(beats, perBar) === 0 ? f : f * 0.55;
}

/** The pendulum's angle (degrees, 0 upright): at one end on each beat, through the middle between. */
export function pendulumAt(beats) {
  return -SWING_DEG * Math.cos(Math.PI * Math.max(0, num(beats, 0)));
}

/** The ring from the play button `age` ms after a bar began: its reach (0..1) and strength, or null. */
export function ringAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= RING_MS) return null;
  const p = a / RING_MS;
  return { reach: easeOut(p), alpha: 0.8 * (1 - p) ** 1.5 };
}

/** The bar number rolling over `age` ms after it changed: the new one rising in, the old one out (px offsets and strengths). */
export function rollAt(age, travel = 12) {
  const e = easeOut(clamp01(num(age, ROLL_MS) / ROLL_MS));
  return { inDy: travel * (1 - e), inA: e, outDy: -travel * e, outA: 1 - e };
}

/** How far through the bar it is (0..1). */
export function barShare(beats, perBar = 4) {
  const per = Math.max(1, Math.round(num(perBar, 4)));
  const b = Math.max(0, num(beats, 0));
  return (b % per) / per;
}

/** How far through its loop it is (0..1), from the loop's start and length in beats. */
export function loopShare(beats, loop) {
  if (!loop || !(loop.lengthBeats > 0)) return 0;
  return clamp01((num(beats, 0) - loop.startBeats) / loop.lengthBeats);
}

/** The count-in's number for a count `left` beats from the start: the beat it counts, 4 3 2 1 in a bar of four. */
export function countInNumber(left, perBar = 4) {
  const l = Math.max(0, Math.ceil(num(left, 0) - 1e-9));
  if (l <= 0) return 0;
  const per = Math.max(1, Math.round(num(perBar, 4)));
  return ((l - 1) % per) + 1;
}

/** A number thrown up: `{ dy, a, scale }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 14) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.45 ? 1 : 1 - (p - 0.45) / 0.55, scale: 1 + 0.4 * (1 - easeOut(p)) };
}

/** How big the tempo numerals are drawn on the beat (1 at rest). */
export function tempoPulseAt(beats) {
  const p = beatPhase(beats);
  return p >= PULSE_SHARE ? 1 : 1 + 0.12 * (1 - p / PULSE_SHARE) ** 2;
}

/**
 * Where the eighths of a bar are drawn (0..1 across it) under `swing` (0 straight, 1 the most): each
 * off-beat as late as the swing plays it, up to two thirds of the way to the next beat (a triplet feel at
 * full swing).
 */
export function swungEighths(perBar = 4, swing = 0) {
  const per = Math.max(1, Math.round(num(perBar, 4)));
  const late = 0.5 + (2 / 3 - 0.5) * clamp01(num(swing, 0));
  const out = [];
  for (let b = 0; b < per; b += 1) {
    out.push({ at: b / per, off: false });
    out.push({ at: (b + late) / per, off: true });
  }
  return out;
}

/** Which eighth of the bar is playing, under the swing: its index in swungEighths. */
export function eighthAt(beats, perBar = 4, swing = 0) {
  const per = Math.max(1, Math.round(num(perBar, 4)));
  const b = Math.max(0, num(beats, 0)) % per;
  const late = 0.5 + (2 / 3 - 0.5) * clamp01(num(swing, 0));
  const beat = Math.floor(b);
  return beat * 2 + (b - beat >= late ? 1 : 0);
}
