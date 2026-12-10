/**
 * drumPadMotion.js — the Drum Pads' motion, as numbers: the Components showcase's thirteenth part
 * (docs/design/component-presets.md, The Drum Pads). Pure: the renderer
 * (editor/DrumPadsRenderer.svelte) asks it how a pad looks some time after a strike, and what a Demo
 * groove plays when; nothing here is a note or a message.
 *
 *   - A strike: the pad flashes and fades, a ring spreads from where it was struck, the pad sinks
 *     under the hit and springs back, light spills onto its neighbours.
 *   - Light: a held pad lit as hard as it was struck, a glow left after it is let go, a pad warmed by
 *     how often it is struck, a pad cut by its choke group pinched out.
 *   - Rolls and flams: each restrike of a roll strobes, a flam's grace note draws as a ghost before
 *     the hit.
 *   - Words: the drum's name or the velocity thrown up off the pad, the header's last hit sliding in.
 *   - The Demo: a groove struck on the pads by itself in Preview, drawn and never sent, never in an
 *     exported plug-in. A hand takes it over, and it starts again after a pause.
 *
 * The strikes the renderer draws come from the preview surface (`DrumPads.__strikes`, each with a
 * sequence number, the pad, the velocity, where on the pad and what kind) or from the Demo here.
 */
import { thrownAt as riseAt } from './stepSequencerMotion.js';

export const DRUM_DEMOS = Object.freeze(['off', 'rock', 'breakbeat', 'four']);
export const DRUM_DEMO_LABELS = Object.freeze({ off: 'Off', rock: 'Rock', breakbeat: 'Breakbeat', four: 'Four on the floor' });
/** What a strike is: a hit, one restrike of a roll, a flam's grace note, or a pad cut by its choke group. */
export const STRIKE_KINDS = Object.freeze(['hit', 'roll', 'grace', 'choke']);

/** How long each effect lasts (ms). */
export const FLASH_MS = 320;
export const RIPPLE_MS = 560;
export const PRESS_MS = 260;
export const SPLASH_MS = 420;
/** How long the splash takes to travel one pad's width. */
export const SPLASH_STEP_MS = 55;
/** How far the splash reaches, in pads' widths. */
export const SPLASH_REACH = 1.6;
export const AFTERGLOW_MS = 900;
/** How quickly heat fades: it falls to a third over this long. */
export const HEAT_TAU_MS = 2600;
export const SNUFF_MS = 260;
export const ROLL_FLASH_MS = 110;
export const GRACE_MS = 260;
export const THROW_MS = 720;
export const TICKER_MS = 240;
/** How long after a hand last struck before the Demo starts again. */
export const DEMO_RESUME_MS = 2000;
/** How long a Demo strike is drawn held, and a drum that rings (an open hat, a cymbal) until something cuts it. */
export const DEMO_GATE_MS = 90;
export const DEMO_RING_MS = 420;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a DrumPads section, each a known word or false. */
export function drumMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    flash: on('flash'),
    ripple: on('ripple'),
    press: on('press'),
    splash: on('splash'),
    velocityLight: on('velocityLight'),
    afterglow: on('afterglow'),
    heat: on('heat'),
    chokeSnuff: on('chokeSnuff'),
    rollStrobe: on('rollStrobe'),
    flamFlash: on('flamFlash'),
    nameThrown: on('nameThrown'),
    velocityThrown: on('velocityThrown'),
    headerTicker: on('headerTicker'),
    demo: DRUM_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}

/** The switches, in the order the inspector lists them. */
export const DRUM_MOTION_SWITCHES = Object.freeze(['flash', 'ripple', 'press', 'splash', 'velocityLight', 'afterglow', 'heat',
  'chokeSnuff', 'rollStrobe', 'flamFlash', 'nameThrown', 'velocityThrown', 'headerTicker']);

/** Whether any of it is on: a grid with none of it draws as it always has. */
export function drumMotionMoves(motion) {
  return motion.demo !== 'off' || DRUM_MOTION_SWITCHES.some((key) => motion[key]);
}

/** How strongly a held pad is lit, by how hard it was struck (velocity 1..127): a third at the softest. */
export function velocityShare(velocity) {
  return 0.3 + 0.7 * clamp01((num(velocity, 100) - 1) / 126);
}

/** The light laid over a pad `age` ms after it was struck (0..1). */
export function flashAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= FLASH_MS ? 0 : (1 - a / FLASH_MS) ** 2;
}

/** The ring from where a pad was struck, `age` ms after: how far out (0..1 of its reach) and how strong, or null. */
export function rippleAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= RIPPLE_MS) return null;
  const p = a / RIPPLE_MS;
  return { reach: easeOut(p), alpha: (1 - p) ** 1.5 };
}

/**
 * How big a pad is drawn `age` ms after it was struck (1 at rest): it sinks under the hit, deeper the
 * harder, and springs back a little past where it was before it settles.
 */
export function pressAt(age, velocity = 100) {
  const a = num(age, -1);
  if (a < 0 || a >= PRESS_MS) return 1;
  const p = a / PRESS_MS;
  const depth = 0.05 + 0.06 * clamp01((num(velocity, 100) - 1) / 126);
  if (p < 0.25) return 1 - depth * easeOut(p / 0.25);
  const q = (p - 0.25) / 0.75;
  return 1 - depth * Math.cos(q * Math.PI * 1.5) * (1 - q) ** 1.4;
}

/** The light spilled onto a pad `distance` pads' widths from one struck `age` ms ago (0..1). */
export function splashAt(age, distance) {
  const d = num(distance, 99);
  if (d <= 0 || d > SPLASH_REACH) return 0;
  const a = num(age, -1) - d * SPLASH_STEP_MS;
  if (a < 0 || a >= SPLASH_MS) return 0;
  return 0.55 * (1 - d / (SPLASH_REACH + 0.4)) * (1 - a / SPLASH_MS) ** 1.5;
}

/** How far apart two pads are, in pads' widths, from their rects and the gap between them. */
export function padDistance(a, b, gap = 0) {
  const ax = a.x + a.w / 2; const ay = a.y + a.h / 2;
  const bx = b.x + b.w / 2; const by = b.y + b.h / 2;
  return Math.hypot((ax - bx) / Math.max(1, a.w + gap), (ay - by) / Math.max(1, a.h + gap));
}

/** The glow a pad keeps `age` ms after it was let go (0..1). */
export function afterglowAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= AFTERGLOW_MS ? 0 : 0.6 * (1 - a / AFTERGLOW_MS) ** 1.5;
}

/** A pad's heat `since` ms after it was `level`. */
export function heatAfter(level, since) {
  return clamp01(num(level, 0) * Math.exp(-Math.max(0, num(since, 0)) / HEAT_TAU_MS));
}

/** A pad's heat once struck, from what it was: harder strikes warm it more. */
export function heatStruck(level, velocity = 100) {
  return clamp01(num(level, 0) + 0.12 + 0.12 * clamp01((num(velocity, 100) - 1) / 126));
}

/** A pad cut by its choke group, `age` ms after: how much of its light is left (0..1) and its strength, or null. */
export function snuffAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= SNUFF_MS) return null;
  const p = a / SNUFF_MS;
  return { size: 1 - p ** 0.7, alpha: 0.95 * (1 - p) };
}

/** The strobe of one restrike of a roll, `age` ms after, the restrikes `interval` ms apart (0..1). */
export function rollFlashAt(age, interval = ROLL_FLASH_MS * 2) {
  const ms = Math.max(30, Math.min(ROLL_FLASH_MS, num(interval, ROLL_FLASH_MS * 2) * 0.8));
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : 0.9 * (1 - a / ms);
}

/** A flam's grace note, `age` ms after: the ghost's size about the pad (1 is the pad) and strength, or null. */
export function graceAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= GRACE_MS) return null;
  const p = a / GRACE_MS;
  return { scale: 1 + 0.16 * easeOut(p), alpha: 0.9 * (1 - p) };
}

/** A word thrown up off a pad: `{ dy, a }` `age` ms after, risen `rise` px, or null once gone. */
export function thrownAt(age, rise = 22) {
  return riseAt(age, rise, THROW_MS);
}

/** The header's last hit sliding in, `age` ms after: how far below it still is (px) and how strong; the one before slides up and out. */
export function tickerAt(age, travel = 10) {
  const p = clamp01(num(age, TICKER_MS) / TICKER_MS);
  const e = easeOut(p);
  return { inDy: travel * (1 - e), inA: e, outDy: -travel * e, outA: 1 - e };
}

/** The velocity as the words thrown say it. */
export function velocityText(velocity) {
  return String(Math.max(1, Math.min(127, Math.round(num(velocity, 100)))));
}

// --- The Demo --------------------------------------------------------------------------------------
//
// Three grooves, two bars of sixteenths each, played round. Each part is a drum by role, found on the
// grid by its General MIDI note (any map whose notes are the kit's, the chromatic one from 36 too),
// or by its place on the grid where none of its notes is there. A step is [step, velocity] and may
// roll (restrikes every thirty-second note to the step given) or flam (a grace note just before it).

/** A role's notes, in the order a pad is looked for, and its place on a grid that has none of them. */
const ROLES = {
  kick: { notes: [36, 35], index: 0 },
  snare: { notes: [38, 40], index: 1 },
  closedHat: { notes: [42, 44], index: 2 },
  openHat: { notes: [46], index: 3, rings: true },
  clap: { notes: [39], index: 4 },
  crash: { notes: [49, 57, 55], index: 5, rings: true },
  tomHigh: { notes: [50, 48], index: 6 },
  tomLow: { notes: [45, 47, 43, 41], index: 7 },
  ride: { notes: [51, 59, 53], index: 8, rings: true },
};

const steps = (list, velocity) => list.map((s) => [s, velocity]);
const eighths = (from, to, loud, soft, skip = []) => {
  const out = [];
  for (let s = from; s < to; s += 2) if (!skip.includes(s)) out.push([s, (s / 2) % 2 ? soft : loud]);
  return out;
};

export const DRUM_GROOVES = Object.freeze({
  rock: {
    bpm: 104,
    parts: {
      crash: [[0, 112]],
      kick: steps([0, 8, 10, 16, 22, 24], 112),
      snare: [[4, 116], [12, 116], [15, 36], [20, 116, { flam: true }], [28, 104, { roll: 32 }]],
      closedHat: eighths(2, 32, 92, 64, [14, 28, 30]),
      openHat: [[14, 98]],
      tomHigh: [[29, 96]],
      tomLow: [[30, 104]],
    },
  },
  breakbeat: {
    bpm: 96,
    parts: {
      kick: [[0, 118], [2, 96], [10, 112], [11, 90], [16, 118], [18, 96], [26, 110]],
      snare: [[4, 118, { flam: true }], [7, 34], [9, 38], [12, 118], [14, 100, { roll: 16 }], [20, 118], [23, 34], [25, 38], [28, 118], [30, 100, { roll: 32 }]],
      closedHat: eighths(0, 32, 96, 70, [6, 22]).concat([[13, 52], [29, 52]]),
      openHat: [[6, 92], [22, 92]],
      ride: [[16, 84]],
    },
  },
  four: {
    bpm: 122,
    parts: {
      crash: [[0, 108]],
      kick: steps([0, 4, 8, 12, 16, 20, 24, 28], 118),
      clap: [[4, 104], [12, 104, { flam: true }], [20, 104], [28, 96, { roll: 32 }]],
      openHat: steps([2, 6, 10, 14, 18, 22, 26, 30], 88),
      closedHat: [1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31].map((s) => [s, s % 4 === 3 ? 58 : 44]),
    },
  },
});

/** The pad a role is played on: its first note on the grid, else its place; null where the grid is too small. */
export function demoPadFor(role, pads = []) {
  const spec = ROLES[role];
  if (!spec || !pads.length) return null;
  for (const note of spec.notes) {
    const pad = pads.find((p) => p.note === note);
    if (pad) return pad;
  }
  return spec.index < pads.length ? pads[spec.index] : null;
}

/** How long a sixteenth of a groove lasts (ms). */
export function demoStepMs(kind) {
  const groove = DRUM_GROOVES[kind];
  return groove ? 60000 / groove.bpm / 4 : 0;
}

/** A Demo strike's place on the pad, near the middle, the same for the same pad and step. */
function strikePoint(padIndex, step) {
  let h = (Math.imul((padIndex + 1) * 73856093 ^ (step + 1) * 19349663, 2654435761) >>> 0);
  const x = 0.5 + ((h & 0xff) / 255 - 0.5) * 0.36;
  h >>>= 8;
  const y = 0.5 + ((h & 0xff) / 255 - 0.5) * 0.36;
  return { x, y };
}

/**
 * One pass of a groove's strikes, by time from the start of its two bars: `{ at, pad, velocity, kind,
 * x, y, hold }`, kind a hit, a roll's restrike, or a flam's grace note, and `hold` how long a hit is
 * drawn held (a drum that rings, longer). Pads by role on `pads`; parts with no pad are left out.
 * Sorted by time.
 */
export function demoPass(kind, pads = []) {
  const groove = DRUM_GROOVES[kind];
  if (!groove) return [];
  const step = demoStepMs(kind);
  const out = [];
  for (const [role, list] of Object.entries(groove.parts)) {
    const pad = demoPadFor(role, pads);
    if (!pad) continue;
    const hold = ROLES[role]?.rings ? DEMO_RING_MS : DEMO_GATE_MS;
    for (const [s, velocity, opts = {}] of list) {
      const at = s * step;
      const point = strikePoint(pad.index, s);
      if (opts.flam) out.push({ at: Math.max(0, at - 40), pad: pad.id, velocity: Math.round(velocity * 0.35), kind: 'grace', ...point });
      out.push({ at, pad: pad.id, velocity, kind: 'hit', ...point, hold });
      if (opts.roll) {
        for (let r = s + 0.5; r < opts.roll; r += 0.5) out.push({ at: r * step, pad: pad.id, velocity: Math.round(velocity * 0.75), kind: 'roll', ...point });
      }
    }
  }
  return out.sort((a, b) => a.at - b.at);
}

/** How long one pass of a groove is (ms): its two bars. */
export function demoPassMs(kind) {
  return 32 * demoStepMs(kind);
}

/**
 * The strikes of a groove from `from` up to `to` ms after the Demo began, played round, each with the
 * time it lands at (`at`, from the Demo's start). `pass` is demoPass's, given so a frame need not
 * work it out again.
 */
export function demoStrikesBetween(kind, from, to, pass) {
  const length = demoPassMs(kind);
  if (!length || !(to > from) || !pass?.length) return [];
  const out = [];
  const start = Math.max(0, from);
  for (let lap = Math.floor(start / length); lap * length < to; lap += 1) {
    const base = lap * length;
    for (const strike of pass) {
      const at = base + strike.at;
      if (at >= start && at < to) out.push({ ...strike, at });
    }
  }
  return out;
}

/** Whether the Demo plays: not while a pad is held, nor for a while after a hand last struck one. */
export function demoPlays(now, handAt, held = false) {
  if (held) return false;
  return !(num(handAt, -Infinity) > -Infinity && num(now, 0) - handAt < DEMO_RESUME_MS);
}

/** The strikes in a list that are new since `seen` (its sequence numbers), in order. */
export function newStrikes(list, seen = 0) {
  return (Array.isArray(list) ? list : []).filter((s) => num(s?.seq, 0) > seen).sort((a, b) => a.seq - b.seq);
}
