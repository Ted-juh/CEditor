/**
 * envelopeMotion.js — an Envelope that runs with the sound it describes: the Components showcase's
 * Envelope, phase 2 (docs/design/component-presets.md, The Envelope).
 *
 * An Envelope's playhead moved only while another control's value moved it (`phaseSourceId`): the
 * envelope had no clock. Now it can run itself: a note starts it through attack and decay at its
 * own times (`timeMax` is the time its width stands for), it waits at the sustain point while the
 * note is held (or loops a stretch of the curve), and goes through release as the note ends. The
 * notes are the panel's own note controls and MIDI in (Run on notes), or a Demo in Preview only;
 * shown, never sent. Everything here draws: nothing changes a value or sends a message.
 *
 *   the voice     what is held, when the note started, when it was let go (createVoice, stepVoice)
 *   the timeline  the envelope's sustain point and loop in time (envelopeTimeline)
 *   the position  where the playhead is now, on which stage of the curve (voicePosition)
 *   the demo      a long note, a rest, a short one released early, a rest (demoGate)
 *   the shapes    the curve sampled, for a morph between two shapes (sampleCurve, mixSamples)
 *
 * Pure: points are the envelope's normalised breakpoints (utils/envelopeLayout.js), times are ms.
 */
import { envValueAt, normalizePoints } from './envelopeLayout.js';

export const ENVELOPE_PLAY_ON = Object.freeze(['off', 'notes']);
export const ENVELOPE_HOLD_MODES = Object.freeze(['sustain', 'loop']);
export const ENVELOPE_TRACES = Object.freeze(['dot', 'comet', 'glow']);
export const ENVELOPE_PLAY_LABELS = Object.freeze({ off: 'Off', notes: 'On notes' });
export const ENVELOPE_HOLD_LABELS = Object.freeze({ sustain: 'At sustain', loop: 'Loop' });
export const ENVELOPE_TRACE_LABELS = Object.freeze({ dot: 'Dot', comet: 'Comet', glow: 'Glow' });
/** The names a stage of an envelope goes by, as `onStage` hears them. */
export const ENVELOPE_STAGES = Object.freeze(['delay', 'attack', 'hold', 'decay', 'sustain', 'release', 'end']);

/** How long a comet's tail lasts, and a ghost of the old shape. */
export const TRAIL_MS = 320;
export const GHOST_HOLD_MS = 300;
export const GHOST_FADE_MS = 700;
const EPS = 1e-6;

const num = (value, fallback) => {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
};
const clamp01 = (n) => (n < 0 ? 0 : n > 1 ? 1 : n);

/** An envelope's motion as its settings give it; every one off by default, drawing as before. */
export function envelopeMotionOf(cfg = {}) {
  const pick = (value, list, fallback) => (list.includes(String(value ?? fallback)) ? String(value ?? fallback) : fallback);
  return {
    playOn: pick(cfg.playOn, ENVELOPE_PLAY_ON, 'off'),
    demo: cfg.demo === true,
    holdMode: pick(cfg.holdMode, ENVELOPE_HOLD_MODES, 'sustain'),
    legato: cfg.legato === true,
    trace: pick(cfg.trace, ENVELOPE_TRACES, 'dot'),
    levelLines: cfg.levelLines === true,
    sweepFill: cfg.sweepFill === true,
    lightStage: cfg.lightStage === true,
    pointPulse: cfg.pointPulse === true,
    sustainBreath: cfg.sustainBreath === true,
    stageNames: cfg.stageNames === true,
    morphMs: Math.max(0, Math.min(2000, Math.round(num(cfg.morphMs, 0)))),
    ghost: cfg.ghost === true,
    drawOn: cfg.drawOn === true,
    pointsIn: cfg.pointsIn === true,
    growHand: cfg.growHand === true,
    dragReadout: cfg.dragReadout === true,
    dragGuides: cfg.dragGuides === true,
  };
}

/** Whether the envelope runs itself: on notes, or (in Preview) on its demo. */
export function envelopeRuns(motion, { testSignals = true } = {}) {
  return motion.playOn === 'notes' || (testSignals && motion.demo);
}

// --- The timeline -----------------------------------------------------------------------------

/**
 * Where the envelope waits and loops, in its own terms: the sustain point's x (null with none), the
 * stretch a note held loops (null unless Loop while held, and then the loop region the envelope
 * marks, or from its first point after the start to the sustain point), and the time its width is.
 */
export function envelopeTimeline(points, cfg = {}, motion = envelopeMotionOf(cfg)) {
  const pts = normalizePoints(points);
  const si = Math.round(num(cfg.sustainIndex, -1));
  const sustainX = si >= 0 && pts[si] ? pts[si].x : null;
  let loop = null;
  if (motion.holdMode === 'loop') {
    const s = Math.round(num(cfg.loopStart, 0));
    const e = Math.round(num(cfg.loopEnd, 0));
    if (cfg.loopEnabled === true && pts[s] && pts[e] && pts[e].x - pts[s].x > EPS) loop = { x0: pts[s].x, x1: pts[e].x };
    else if (sustainX !== null && pts[1] && sustainX - pts[1].x > EPS) loop = { x0: pts[1].x, x1: sustainX };
  }
  return { sustainX, loop, timeMs: Math.max(50, num(cfg.timeMax, 1000)), sustainIndex: si };
}

/** Where the playhead is `elapsed` ms after a note began, while it is held. */
export function heldPhase(tl, elapsed) {
  const x = Math.max(0, num(elapsed, 0)) / tl.timeMs;
  if (tl.loop) {
    if (x < tl.loop.x1) return x;
    const len = tl.loop.x1 - tl.loop.x0;
    return tl.loop.x0 + ((x - tl.loop.x1) % len);
  }
  if (tl.sustainX === null) return Math.min(1, x);
  return Math.min(x, tl.sustainX);
}

// --- The voice --------------------------------------------------------------------------------

/** A voice before any note: nothing held, nothing playing. */
export function createVoice() {
  return { held: [], gate: false, startAt: -1, releaseAt: -1, releaseFrom: 0 };
}

/**
 * The voice once the notes held are `held` at `now`: a note that was not held starts it again from
 * the beginning (with Legato, only when nothing was held), the last note let go releases it.
 */
export function stepVoice(voice, held, now, tl, { legato = false } = {}) {
  const notes = [...new Set([...(held ?? [])].map(Number).filter(Number.isFinite))].sort((a, b) => a - b);
  const prev = voice ?? createVoice();
  const fresh = notes.some((n) => !prev.held.includes(n));
  const next = { ...prev, held: notes, gate: notes.length > 0 };
  if (fresh && (!legato || !prev.gate)) {
    next.startAt = now;
    next.releaseAt = -1;
  } else if (prev.gate && !next.gate && prev.startAt >= 0) {
    next.releaseAt = now;
    // Let go before the sustain point: the release goes from the sustain point, as the level does.
    next.releaseFrom = Math.max(heldPhase(tl, now - prev.startAt), tl.sustainX ?? 0);
  }
  return next;
}

/** The stage a segment of the curve is: its point's own name on a linked graph, else its shape. */
export function segmentStage(points, index, sustainIndex = -1) {
  const pts = normalizePoints(points);
  const p0 = pts[index - 1];
  const p1 = pts[index];
  if (!p0 || !p1) return 'end';
  const own = String(p1.id ?? '').toLowerCase();
  if (ENVELOPE_STAGES.includes(own) && own !== 'sustain' && own !== 'end') return own;
  if (sustainIndex >= 0 && index > sustainIndex) return 'release';
  if (p1.y > p0.y + EPS) return 'attack';
  if (Math.abs(p1.y - p0.y) <= EPS) return p0.y <= EPS ? 'delay' : 'hold';
  return 'decay';
}

/** The segment the playhead is in at `phase`: the index of the point it ends at. */
export function segmentAt(points, phase) {
  const pts = normalizePoints(points);
  for (let i = 1; i < pts.length; i += 1) if (phase < pts[i].x - EPS || (i === pts.length - 1)) return i;
  return Math.max(1, pts.length - 1);
}

/**
 * Where the playhead is at `now`: `{ active, phase, segment, stage, holding }`. Inactive before the
 * first note and once the release (or a run without a sustain point) reaches the end.
 */
export function voicePosition(voice, points, tl, now) {
  const idle = { active: false, phase: 0, segment: 0, stage: 'end', holding: false };
  if (!voice || voice.startAt < 0) return idle;
  let phase;
  let holding = false;
  if (voice.releaseAt < 0 || tl.sustainX === null) {
    phase = heldPhase(tl, now - voice.startAt);
    if (tl.sustainX === null && phase >= 1) return { ...idle, phase: 1 };
    holding = tl.sustainX !== null && !tl.loop && phase >= tl.sustainX - EPS;
  } else {
    phase = voice.releaseFrom + (now - voice.releaseAt) / tl.timeMs;
    if (phase >= 1) return { ...idle, phase: 1 };
  }
  const segment = segmentAt(points, phase);
  const stage = holding ? 'sustain' : segmentStage(points, segment, tl.sustainIndex);
  return { active: true, phase: clamp01(phase), segment, stage, holding };
}

// --- The demo ---------------------------------------------------------------------------------

/**
 * The notes the demo holds `t` ms into it: a long note that reaches the sustain point and waits
 * there, a second note pressed while it is held (which starts the envelope again, or with Legato
 * carries on), both let go and a rest the release fits in, then a short note let go before the
 * sustain point, and a rest. Timed by the envelope's own times, so every envelope shows its stages.
 */
export const DEMO_NOTE = 60;
export function demoNotes(t, tl) {
  const toSustain = (tl.sustainX ?? 0.6) * tl.timeMs;
  const release = (1 - (tl.sustainX ?? 0.6)) * tl.timeMs + 500;
  const long = toSustain + 1400;
  const second = [toSustain + 500, toSustain + 950];
  const short = Math.max(120, toSustain * 0.35);
  const cycle = long + release + short + release;
  const u = ((num(t, 0) % cycle) + cycle) % cycle;
  const held = [];
  if (u < long) held.push(DEMO_NOTE);
  if (u >= second[0] && u < second[1]) held.push(DEMO_NOTE + 7);
  if (u >= long + release && u < long + release + short) held.push(DEMO_NOTE + 4);
  return held;
}
/** Whether the demo holds any note `t` ms into it. */
export function demoGate(t, tl) {
  return demoNotes(t, tl).length > 0;
}

// --- Shapes -----------------------------------------------------------------------------------

/** The curve as `n` levels at evenly spaced x, for a morph between two shapes. */
export function sampleCurve(points, n = 96) {
  const count = Math.max(2, Math.round(num(n, 96)));
  return Array.from({ length: count }, (_, i) => envValueAt(points, i / (count - 1)));
}

/** Two sampled curves mixed `p` of the way from the first to the second. */
export function mixSamples(from, to, p) {
  const t = clamp01(num(p, 1));
  return to.map((y, i) => (from?.[i] ?? y) + (y - (from?.[i] ?? y)) * t);
}

/** Two point lists mixed, point for point, when they have as many points; else the second. */
export function mixPoints(from, to, p) {
  const a = normalizePoints(from);
  const b = normalizePoints(to);
  if (a.length !== b.length) return b;
  const t = clamp01(num(p, 1));
  return b.map((q, i) => ({ ...q, x: a[i].x + (q.x - a[i].x) * t, y: a[i].y + (q.y - a[i].y) * t }));
}

/** How far a morph of `ms` has got after `elapsed`, eased out. */
export function morphProgress(elapsed, ms) {
  if (!(ms > 0)) return 1;
  const p = clamp01(num(elapsed, ms) / ms);
  return 1 - (1 - p) ** 3;
}

/** How visible the ghost of the old shape is `sinceLast` ms after the last change: held, then fading. */
export function ghostOpacity(sinceLast) {
  const t = num(sinceLast, Infinity);
  if (t < GHOST_HOLD_MS) return 0.55;
  return Math.max(0, 0.55 * (1 - (t - GHOST_HOLD_MS) / GHOST_FADE_MS));
}

/** A comet's tail: the positions of the last TRAIL_MS, each with how bright it still is. */
export function trailOf(history, now) {
  return (history ?? [])
    .map((p) => ({ ...p, alpha: 1 - (now - p.at) / TRAIL_MS }))
    .filter((p) => p.alpha > 0 && p.alpha < 1);
}
