/**
 * recorderMotion.js — the Phrase Recorder's motion, as numbers: the Components showcase's twenty-second
 * part (docs/design/component-presets.md, The Recorder). Pure: the renderer (editor/RecorderRenderer.svelte)
 * asks it what a Demo's take, state and playhead are, which notes sound under the playhead, and how a
 * flash or a thrown name looks some time after; nothing here is a note sent.
 *
 *   - Playback: each note lit as the playhead plays it, a glow along the playhead, each note's name
 *     thrown up as it starts, the row label of what is sounding lit.
 *   - Record: the face rimmed in red while it records (blinking while armed), a note being recorded
 *     drawn growing with a bright tip, older passes fading back under the newest, the count-in's beats.
 *   - Take: a stalk under each note as tall as it was played, the melody's contour through the notes in
 *     time, the roll flashing as the playhead comes round.
 *   - The Demo: a take drawn playing back by itself (play), or a hand drawn as one counting in,
 *     recording a pass, playing it, overdubbing another and playing both (record), in Preview only,
 *     never a note sent, never in an exported plug-in; a hand that arms the real recorder takes it over.
 */
import { rowLabelFor } from './noteRecorderLayout.js';

export const RECORDER_DEMOS = Object.freeze(['off', 'play', 'record']);
export const RECORDER_DEMO_LABELS = Object.freeze({ off: 'Off', play: 'Play', record: 'Record' });

/** How long each thing lasts (ms). */
export const THROW_MS = 760;
export const SEAM_MS = 420;
/** How long after a hand last armed or stopped the recorder before the Demo plays again. */
export const DEMO_RESUME_MS = 2000;
/** The Record demo's laps: count in, record, play, overdub, play, then again from nothing. */
export const RECORD_LAPS = Object.freeze(['armed', 'recording', 'idle', 'overdub', 'idle']);

/** The take a Demo draws: a phrase in C minor, and a second pass over it, an octave up. */
export const DEMO_TAKE = Object.freeze([
  { t: 0, note: 60, velocity: 100, dur: 0.1, pass: 0 },
  { t: 0.125, note: 63, velocity: 80, dur: 0.06, pass: 0 },
  { t: 0.25, note: 67, velocity: 112, dur: 0.1, pass: 0 },
  { t: 0.375, note: 65, velocity: 70, dur: 0.06, pass: 0 },
  { t: 0.5, note: 70, velocity: 120, dur: 0.18, pass: 0 },
  { t: 0.6875, note: 67, velocity: 85, dur: 0.06, pass: 0 },
  { t: 0.75, note: 63, velocity: 95, dur: 0.1, pass: 0 },
  { t: 0.875, note: 60, velocity: 75, dur: 0.1, pass: 0 },
  { t: 0.0625, note: 72, velocity: 90, dur: 0.05, pass: 1 },
  { t: 0.3125, note: 75, velocity: 104, dur: 0.05, pass: 1 },
  { t: 0.5625, note: 74, velocity: 80, dur: 0.08, pass: 1 },
  { t: 0.8125, note: 72, velocity: 108, dur: 0.08, pass: 1 },
].map((e) => Object.freeze(e)));

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const wrap01 = (v) => ((num(v, 0) % 1) + 1) % 1;
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Recorder section, each a known word or false. */
export function recorderMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    noteFlash: on('noteFlash'),
    headGlow: on('headGlow'),
    noteThrown: on('noteThrown'),
    rowLight: on('rowLight'),
    recPulse: on('recPulse'),
    inkTip: on('inkTip'),
    passFade: on('passFade'),
    countInBig: on('countInBig'),
    velocityStalks: on('velocityStalks'),
    contour: on('contour'),
    seamFlash: on('seamFlash'),
    demo: RECORDER_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const RECORDER_MOTION_SWITCHES = Object.freeze([
  'noteFlash', 'headGlow', 'noteThrown', 'rowLight', 'recPulse', 'inkTip', 'passFade', 'countInBig', 'velocityStalks', 'contour', 'seamFlash',
]);
/** Whether any of it is on: a recorder with none of it draws as it always has. */
export function recorderMoves(motion) {
  return motion.demo !== 'off' || RECORDER_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** The Play demo `t` ms in, over a loop of `loopSeconds`: the take, the playhead, the state. */
export function playDemoAt(t, loopSeconds = 4) {
  const ms = Math.max(0, num(t, 0));
  const loop = Math.max(0.25, num(loopSeconds, 4)) * 1000;
  return { state: 'idle', playing: true, phase: (ms % loop) / loop, events: DEMO_TAKE.map((e) => ({ ...e })), growing: [], countLeft: 0, lap: Math.floor(ms / loop) };
}

/**
 * The Record demo `t` ms in, over a loop of `loopSeconds`: a lap counted in, a pass recorded as the
 * playhead goes (each note appearing as it is reached, the one held drawn growing), a lap played, a
 * second pass overdubbed, a lap played, and again from nothing. The state, the take so far, the notes
 * growing, and the count-in's beats left (four to a lap) while armed.
 */
export function recordDemoAt(t, loopSeconds = 4) {
  const ms = Math.max(0, num(t, 0));
  const loop = Math.max(0.25, num(loopSeconds, 4)) * 1000;
  const lapAll = Math.floor(ms / loop);
  const lap = lapAll % RECORD_LAPS.length;
  const phase = (ms % loop) / loop;
  const state = RECORD_LAPS[lap];
  const pass0 = DEMO_TAKE.filter((e) => e.pass === 0);
  const pass1 = DEMO_TAKE.filter((e) => e.pass === 1);
  // What a pass being recorded holds so far: its notes reached, the one still held cut at the playhead.
  const recorded = (pass) => pass.filter((e) => e.t <= phase).map((e) => (e.t + e.dur > phase ? { ...e, dur: Math.max(0.004, phase - e.t), held: true } : { ...e }));
  let events = [];
  if (state === 'recording') events = recorded(pass0);
  else if (lap === 2) events = pass0.map((e) => ({ ...e }));
  else if (state === 'overdub') events = [...pass0.map((e) => ({ ...e })), ...recorded(pass1)];
  else if (lap === 4) events = DEMO_TAKE.map((e) => ({ ...e }));
  const growing = events.filter((e) => e.held);
  const countLeft = state === 'armed' ? 4 - Math.floor(phase * 4) : 0;
  return { state, playing: state !== 'armed', phase, events, growing, countLeft, lap: lapAll };
}

/** Whether the Demo plays: not while the real recorder is armed or recording, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Playback -------------------------------------------------------------------------------------------

/** Whether a note sounds at a phase (inside it, round the seam for one held across it). */
export function sounding(event, phase) {
  const p = wrap01(phase);
  const start = wrap01(event?.t);
  const end = start + Math.max(0, num(event?.dur, 0));
  return (p >= start && p < end) || (end > 1 && p < end - 1);
}
/** The notes that began between two phases, round the seam too. */
export function notesStarted(events = [], prev, phase) {
  const a = wrap01(prev);
  const b = wrap01(phase);
  if (a === b) return [];
  return events.filter((e) => {
    const x = wrap01(e.t);
    return a < b ? x > a && x <= b : x > a || x <= b;
  });
}
/** Whether the playhead came round the loop's seam between two phases. */
export function lapped(prev, phase) {
  return num(phase, 0) < num(prev, 0) - 0.5;
}
/** A note's name as it is thrown, as the gutter writes it. */
export function noteText(note, flats = true) {
  return rowLabelFor(note, flats);
}
/** A word thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 18) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = SEAM_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}

// --- Record ---------------------------------------------------------------------------------------------

/** The red rim's strength `t` ms in: a steady swell while recording, a blink while armed (0..1). */
export function rimAt(t, state) {
  const ms = Math.max(0, num(t, 0));
  if (state === 'armed') return (Math.floor(ms / 400) % 2) === 0 ? 1 : 0.25;
  if (state === 'recording' || state === 'overdub') return 0.55 + 0.45 * Math.sin(ms * 0.008);
  return 0;
}
/** How bright a pass is drawn, by how many passes are newer than it (1 the newest, then fading back). */
export function passAlpha(pass, newest) {
  const behind = Math.max(0, num(newest, 0) - num(pass, 0));
  return Math.max(0.25, 1 - behind * 0.45);
}

// --- Take -----------------------------------------------------------------------------------------------

/** The melody's contour: the take's notes in time, the highest of any that start together. */
export function contourOf(events = []) {
  const byTime = new Map();
  for (const e of events) {
    const t = wrap01(e.t);
    if (!byTime.has(t) || byTime.get(t).note < e.note) byTime.set(t, e);
  }
  return [...byTime.values()].sort((a, b) => a.t - b.t);
}
/** How tall a velocity stalk is, as a share of its strip (0..1). */
export function stalkOf(velocity) {
  return Math.max(0.08, Math.min(1, num(velocity, 100) / 127));
}
