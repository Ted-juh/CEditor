/**
 * noteRibbonMotion.js — the Note Ribbon's motion, as numbers: the Components showcase's sixteenth part
 * (docs/design/component-presets.md, The Note Ribbon). Pure: the renderer
 * (editor/NoteRibbonRenderer.svelte) asks it where a Demo's finger is, how the touch looks some time
 * after something happened, and what the words say; nothing here is a note or a message.
 *
 *   - The touch: the zone under it lit, a trail of where it slid, a ring where it landed, the bubble
 *     rising while held.
 *   - The notes: each one's name thrown up, the scale's degrees under its zones, the interval from
 *     the note before, the zones just played glowing as they fade.
 *   - Glide: a bubble riding on the touch with its note (and its cents, gliding), and in snap mode the
 *     touch drawn pulling to its zone's centre.
 *   - The Demo: a finger on the strip by itself in Preview (a melody, a glide, an arpeggio), drawn and
 *     never sent, never in an exported plug-in; a hand takes it over and it plays again after a pause.
 */
export const RIBBON_DEMOS = Object.freeze(['off', 'melody', 'glide', 'arpeggio']);
export const RIBBON_DEMO_LABELS = Object.freeze({ off: 'Off', melody: 'Melody', glide: 'Glide', arpeggio: 'Arpeggio' });

/** How long each thing lasts (ms). */
export const GLOW_FADE_MS = 220;
export const TRAIL_MS = 600;
export const RIPPLE_MS = 520;
export const LIFT_MS = 140;
export const LIFT_SCALE = 1.4;
export const THROW_MS = 760;
export const INTERVAL_MS = 1100;
export const AFTERGLOW_MS = 1200;
export const PULL_MS = 140;
/** How long after a hand last let go before the Demo plays again. */
export const DEMO_RESUME_MS = 2000;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeOut = (t) => 1 - (1 - t) ** 3;
const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2);

/** The motion settings of a NoteRibbon section, each a known word or false. */
export function ribbonMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    zoneGlow: on('zoneGlow'),
    trail: on('trail'),
    ripple: on('ripple'),
    lift: on('lift'),
    noteThrown: on('noteThrown'),
    scaleDegrees: on('scaleDegrees'),
    interval: on('interval'),
    afterglow: on('afterglow'),
    pitchBubble: on('pitchBubble'),
    snapPull: on('snapPull'),
    demo: RIBBON_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const RIBBON_MOTION_SWITCHES = Object.freeze(['zoneGlow', 'trail', 'ripple', 'lift', 'noteThrown', 'scaleDegrees', 'interval',
  'afterglow', 'pitchBubble', 'snapPull']);
/** Whether any of it is on: a strip with none of it draws as it always has. */
export function ribbonMoves(motion) {
  return motion.demo !== 'off' || RIBBON_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo ------------------------------------------------------------------------------------------
//
// A finger's part, by scale degree: an index into the strip's in-key zones, from its lowest. Each step is
// [degree, beats]; the finger is down for most of a step and up for the rest, so each note lands anew.

const MELODY = { bpm: 100, held: 0.85, steps: [[0, 1], [2, 1], [4, 1], [3, 0.5], [2, 0.5], [1, 1], [0, 1], [4, 1], [5, 0.5], [4, 0.5], [2, 1], [0, 2]] };
const ARPEGGIO = { bpm: 120, held: 0.7, steps: [0, 2, 4, 7, 9, 7, 4, 2].map((d) => [d, 0.5]) };

function walkAt(part, t) {
  const beat = 60000 / part.bpm;
  const total = part.steps.reduce((n, [, beats]) => n + beats, 0) * beat;
  let at = Math.max(0, num(t, 0)) % total;
  for (const [degree, beats] of part.steps) {
    const len = beats * beat;
    if (at < len) return at < len * part.held ? degree : null;
    at -= len;
  }
  return null;
}

/**
 * Where the Demo's finger is `t` ms after it began, on a strip of `zones` (the renderer's, in-key
 * flagged), `glide` true for a strip that glides: `{ t, note, pitch }` with `t` along the strip (0..1),
 * or null while the finger is up. `range` is the strip's lowest and highest note, for a glide.
 */
export function demoTouchAt(kind, t, zones = [], { glide = false, range = null } = {}) {
  if (!zones.length) return null;
  const inKey = zones.filter((z) => z.inScale !== false);
  const lo = range?.lo ?? zones[0].note;
  const hi = range?.hi ?? zones.at(-1).note;
  const at = (note) => {
    if (glide) return { t: clamp01((note - lo) / Math.max(1, hi - lo)), note, pitch: note };
    const zone = zones.find((z) => z.note === note) ?? zones[0];
    return { t: (zone.index + 0.5) / zones.length, note: zone.note, pitch: null };
  };
  if (kind === 'melody' || kind === 'arpeggio') {
    const degree = walkAt(kind === 'melody' ? MELODY : ARPEGGIO, t);
    if (degree === null || !inKey.length) return null;
    return at(inKey[Math.min(inKey.length - 1, degree)].note);
  }
  if (kind === 'glide') {
    // Up the strip, a vibrato at the top, and back down; never lifted.
    const period = 6400;
    const p = (Math.max(0, num(t, 0)) % period) / period;
    let along;
    if (p < 0.4) along = 0.08 + 0.74 * easeInOut(p / 0.4);
    else if (p < 0.6) along = 0.82 + 0.012 * Math.sin(((p - 0.4) / 0.2) * Math.PI * 10);
    else along = 0.82 - 0.74 * easeInOut((p - 0.6) / 0.4);
    if (glide) {
      const pitch = lo + along * (hi - lo);
      return { t: along, note: Math.round(pitch), pitch };
    }
    const zone = zones[Math.min(zones.length - 1, Math.floor(along * zones.length))];
    return { t: along, note: zone.note, pitch: null };
  }
  return null;
}

/** Whether the Demo plays: not while a hand is on the strip, nor for a while after it let go. */
export function demoPlays(now, releasedAt, touched = false) {
  if (touched) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- What happened, by time ----------------------------------------------------------------------------

/** The glow left on a zone `age` ms after the touch left it (0..1). */
export function glowFadeAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= GLOW_FADE_MS ? 0 : 1 - a / GLOW_FADE_MS;
}

/** Dots of where the touch slid: `{ t, a }` from samples `{ t, at }` in the last TRAIL_MS, one each 25 ms. */
export function trailOf(samples = [], now = 0) {
  const out = [];
  let lastAt = Infinity;
  for (let i = samples.length - 1; i >= 0; i -= 1) {
    const s = samples[i];
    const age = num(now, 0) - s.at;
    if (age < 0 || age >= TRAIL_MS) continue;
    if (lastAt - s.at < 25) continue;
    lastAt = s.at;
    out.push({ t: s.t, a: 0.6 * (1 - age / TRAIL_MS) });
  }
  return out.slice(1);
}

/** A ring where the touch landed, `age` ms after: its reach (0..1) and strength, or null. */
export function rippleAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= RIPPLE_MS) return null;
  const p = a / RIPPLE_MS;
  return { reach: easeOut(p), alpha: 0.85 * (1 - p) ** 1.5 };
}

/** How big the touch's bubble is drawn `age` ms after the finger landed (`held`) or lifted. */
export function liftScale(age, held) {
  const e = easeOut(clamp01(num(age, LIFT_MS) / LIFT_MS));
  return held ? 1 + (LIFT_SCALE - 1) * e : LIFT_SCALE - (LIFT_SCALE - 1) * e;
}

/** A word thrown up: `{ dy, a }` `age` ms after, risen `rise` px, or null once gone. */
export function thrownAt(age, rise = 18) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}

/** The interval's label `age` ms after the note changed: how strong (0..1). */
export function intervalAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= INTERVAL_MS) return 0;
  return a < INTERVAL_MS * 0.6 ? 1 : 1 - (a - INTERVAL_MS * 0.6) / (INTERVAL_MS * 0.4);
}

/** The glow a zone keeps `age` ms after it was last played (0..1). */
export function afterglowAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= AFTERGLOW_MS ? 0 : 0.55 * (1 - a / AFTERGLOW_MS) ** 1.4;
}

/** In snap mode, how far the drawn touch has pulled from the finger to its zone's centre, `age` ms after it moved (0..1). */
export function pullAt(age) {
  return easeOut(clamp01(num(age, PULL_MS) / PULL_MS));
}

// --- Words ---------------------------------------------------------------------------------------------

const INTERVALS = ['P1', 'm2', 'M2', 'm3', 'M3', 'P4', 'TT', 'P5', 'm6', 'M6', 'm7', 'M7', 'P8'];

/** The interval from one note to the next, as a musician writes it: "M3 ↑", "P5 ↓", "P8 + M2 ↑", "P1". */
export function intervalText(from, to) {
  const d = Math.round(num(to, 0) - num(from, 0));
  if (d === 0) return 'P1';
  const size = Math.abs(d);
  const arrow = d > 0 ? '↑' : '↓';
  if (size <= 12) return `${INTERVALS[size]} ${arrow}`;
  return `P8 + ${INTERVALS[size - 12] ?? `${size - 12}st`} ${arrow}`;
}

/** A note's degree in a scale (1 for the root), or 0 where it is not in it. `scale` is the scale's steps from the root. */
export function scaleDegreeOf(note, keyPc, scale = []) {
  const step = ((Math.round(num(note, 0)) - Math.round(num(keyPc, 0))) % 12 + 12) % 12;
  const i = (Array.isArray(scale) ? scale : []).indexOf(step);
  return i < 0 ? 0 : i + 1;
}
