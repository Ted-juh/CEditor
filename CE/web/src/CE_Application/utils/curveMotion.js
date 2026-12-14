/**
 * curveMotion.js — a Curve Display that moves: the Components showcase's Curve Display
 * (docs/design/component-presets.md, The Curve Display).
 *
 * A Curve Display drew its curve where its values put it and nothing else. Its motion is how that
 * curve and its dots are drawn as they change and under the hand, and a Demo that moves them in
 * Preview only. Everything here draws: nothing changes a value or sends a message, and a control the
 * display follows is never moved by a Demo.
 *
 *   the curve   drawn on as the panel opens, a new shape eased into, the old one left as a ghost,
 *               the line lit while it changes
 *   the dot     grown under the hand, a ring from a touch, guides and a readout while dragged
 *   a filter    its peak lit by its resonance, a line down from the cutoff, the stop band shaded
 *   an EQ       the band in hand's own bell, its gain thrown up as it is let go, a tick at flat
 *   a wave      scrolled, a dot riding it, its shading swelling as its level changes
 *   the demo    a filter swept, an equaliser's bands toured, a waveform's shapes cycled
 *
 * Pure: positions are the plot's pixels (utils/curveLayout.js), times are ms.
 */
import { CURVE_WAVE_SHAPES, curveMode } from './curveLayout.js';

export const CURVE_DEMOS = Object.freeze(['off', 'sweep', 'tour', 'cycle']);
export const CURVE_DEMO_LABELS = Object.freeze({ off: 'Off', sweep: 'Sweep (filter)', tour: 'Band tour (EQ)', cycle: 'Shape cycle (wave)' });
/** The mode each Demo moves: a Demo on a display in another mode moves nothing. */
export const CURVE_DEMO_MODE = Object.freeze({ sweep: 'filter', tour: 'eq', cycle: 'wave' });

/** The switches each mode alone can show; the rest play on any curve. */
export const CURVE_FILTER_SWITCHES = Object.freeze(['peakGlow', 'cutoffLine', 'stopBand']);
export const CURVE_EQ_SWITCHES = Object.freeze(['bandLit', 'gainThrown', 'flatTick']);
export const CURVE_WAVE_SWITCHES = Object.freeze(['waveScroll', 'scanDot', 'levelBreath']);
/** What plays under the hand: a hand must be able to take the dot. */
export const CURVE_HAND_SWITCHES = Object.freeze(['growHand', 'touchRipple', 'dragGuides', 'dragReadout']);
export const CURVE_SWITCHES = Object.freeze([
  'drawOn', 'ghost', 'lineGlow', ...CURVE_HAND_SWITCHES, ...CURVE_FILTER_SWITCHES, ...CURVE_EQ_SWITCHES, ...CURVE_WAVE_SWITCHES,
]);

export const DRAW_ON_MS = 900;
export const GHOST_HOLD_MS = 300;
export const GHOST_FADE_MS = 700;
export const GLOW_MS = 600;
export const RIPPLE_MS = 520;
export const THROW_MS = 900;
export const TICK_MS = 420;
export const BREATH_MS = 700;
export const GROW_MS = 140;
/** How long one cycle of a scrolled waveform takes to pass, and a scan dot to cross the plot. */
export const SCROLL_MS = 1600;
export const SCAN_MS = 2400;
/** After a hand lets go, how long before a Demo carries on. */
export const DEMO_RESUME_MS = 1500;
export const MORPH_MAX_MS = 2000;

const num = (value, fallback) => {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
};
const clamp01 = (n) => (n < 0 ? 0 : n > 1 ? 1 : n);
// How long ago something happened. The renderer stamps what happened with the time it happened and
// draws at the time of its last frame, which is a moment earlier: that is no time ago, not never.
const sinceOf = (since) => Math.max(0, num(since, Infinity));

/** A display's motion as its settings give it; every one off by default, drawing as before. */
export function curveMotionOf(cfg = {}) {
  const demo = CURVE_DEMOS.includes(String(cfg.demo ?? 'off')) ? String(cfg.demo ?? 'off') : 'off';
  const motion = { demo, morphMs: Math.max(0, Math.min(MORPH_MAX_MS, Math.round(num(cfg.morphMs, 0)))) };
  for (const key of CURVE_SWITCHES) motion[key] = cfg[key] === true;
  return motion;
}

/** Whether any of it is on: the display is then told what the hand is doing and whether a Demo may run. */
export function curveMoves(motion) {
  return motion.demo !== 'off' || motion.morphMs > 0 || CURVE_SWITCHES.some((key) => motion[key]);
}

/** The Demo that runs on a display in this mode, or 'off': a sweep moves a filter and nothing else. */
export function curveDemoFor(motion, cfg) {
  return CURVE_DEMO_MODE[motion.demo] === curveMode(cfg) ? motion.demo : 'off';
}

/** Whether a Demo is moving it now: not while a hand holds it, nor for a while after it lets go. */
export function demoRuns(now, { held = false, releasedAt = -1 } = {}) {
  if (held) return false;
  return releasedAt < 0 || now - releasedAt >= DEMO_RESUME_MS;
}

// --- The demos --------------------------------------------------------------------------------

/** A filter swept: the cutoff up and down the plot, the resonance rising and falling slower. */
export function demoSweep(t) {
  const u = Math.max(0, num(t, 0));
  return {
    cutoff: clamp01(0.5 + 0.36 * Math.sin((u / 4200) * Math.PI * 2 - Math.PI / 2)),
    resonance: clamp01(0.45 + 0.4 * Math.sin((u / 6400) * Math.PI * 2)),
  };
}

/** How long a band is in hand on a tour, and the rest before the next. */
export const TOUR_BAND_MS = 1800;
export const TOUR_REST_MS = 500;
/**
 * An equaliser toured `t` ms in: `{ band, gain }`, the band in hand (-1 between two) and the gain it
 * is drawn at: lifted, dropped and brought back to where it was, so each crosses flat on its way.
 */
export function demoTour(t, count, rest = 0.5) {
  const n = Math.max(0, Math.round(num(count, 0)));
  if (!n) return { band: -1, gain: rest };
  const step = TOUR_BAND_MS + TOUR_REST_MS;
  const u = ((Math.max(0, num(t, 0)) % (step * n)) + step * n) % (step * n);
  const band = Math.floor(u / step);
  const p = (u - band * step) / TOUR_BAND_MS;
  if (p >= 1) return { band: -1, gain: rest };
  // Up to a lift, down through flat to a cut, back to rest.
  const swing = Math.sin(p * Math.PI * 2) * 0.36;
  return { band, gain: clamp01(num(rest, 0.5) + swing) };
}

/** How long a waveform stays each shape as its Demo cycles them. */
export const CYCLE_SHAPE_MS = 1500;
/** The shape a waveform is drawn as `t` ms into its Demo: each in turn. */
export function demoShape(t) {
  const index = Math.floor(Math.max(0, num(t, 0)) / CYCLE_SHAPE_MS) % CURVE_WAVE_SHAPES.length;
  return CURVE_WAVE_SHAPES[index];
}

// --- The curve --------------------------------------------------------------------------------

/** How much of the curve is drawn `elapsed` ms after the panel opened, eased out: 0 none, 1 all. */
export function drawnOn(elapsed) {
  const p = clamp01(num(elapsed, DRAW_ON_MS) / DRAW_ON_MS);
  return 1 - (1 - p) ** 2;
}

/** The height of a drawn curve at `x`, between its points; the first of two points at one x. */
export function curveYAt(points, x) {
  const list = points ?? [];
  if (!list.length) return 0;
  if (x <= list[0].x) return list[0].y;
  for (let i = 1; i < list.length; i += 1) {
    const a = list[i - 1], b = list[i];
    if (x <= b.x) return b.x - a.x <= 1e-9 ? a.y : a.y + ((b.y - a.y) * (x - a.x)) / (b.x - a.x);
  }
  return list[list.length - 1].y;
}

/** A drawn curve as `n` heights at evenly spaced x from `x0` across `w`, for a morph between two. */
export function sampleCurveYs(points, x0, w, n = 96) {
  const count = Math.max(2, Math.round(num(n, 96)));
  return Array.from({ length: count }, (_, i) => curveYAt(points, x0 + (i / (count - 1)) * w));
}

/** Two sampled curves mixed `p` of the way from the first to the second, as plot points. */
export function mixCurveYs(from, to, p, x0, w) {
  const t = clamp01(num(p, 1));
  return to.map((y, i) => ({ x: x0 + (i / (to.length - 1)) * w, y: (from?.[i] ?? y) + (y - (from?.[i] ?? y)) * t }));
}

/** How far a morph of `ms` has got after `elapsed`, eased out. */
export function morphProgress(elapsed, ms) {
  if (!(ms > 0)) return 1;
  const p = clamp01(num(elapsed, ms) / ms);
  return 1 - (1 - p) ** 3;
}

/** How visible the ghost of the old shape is `since` ms after the change: held, then fading. */
export function ghostOpacity(since) {
  const t = sinceOf(since);
  if (t < GHOST_HOLD_MS) return 0.5;
  return Math.max(0, 0.5 * (1 - (t - GHOST_HOLD_MS) / GHOST_FADE_MS));
}

/** How lit the line is `since` ms after the curve last changed: full as it changes, fading after. */
export function glowAt(since) {
  return Math.max(0, 1 - sinceOf(since) / GLOW_MS);
}

/**
 * What a curve is, apart from where it sits: a filter's type and slope, an equaliser's kinds, a
 * waveform's shape. A change of it is a change of shape (Morph, Ghost); a cutoff moving is not.
 */
export function curveShapeKey(mode, { filter = null, bands = [], wave = null } = {}) {
  if (mode === 'wave') return `wave:${wave?.shape ?? ''}`;
  if (mode === 'eq') return `eq:${bands.map((band) => band?.kind ?? '').join(',')}`;
  return `filter:${filter?.filterType ?? ''}/${filter?.slope ?? ''}`;
}

// --- The dot ----------------------------------------------------------------------------------

/** How much bigger the dot is drawn: a little under the pointer, more while it is held. */
export function growScale(hover, held) {
  return held ? 1.6 : hover ? 1.3 : 1;
}

/** A ring from a touch `since` ms on: `{ r, alpha }` about a dot of radius `dotR`, or null once gone. */
export function rippleAt(since, dotR = 6) {
  const t = sinceOf(since);
  if (t >= RIPPLE_MS) return null;
  const p = t / RIPPLE_MS;
  return { r: dotR + (1 - (1 - p) ** 2) * dotR * 4, alpha: 0.7 * (1 - p) };
}

/** Something thrown up from a dot `since` ms on: `{ dy, alpha }`, or null once gone. */
export function thrownAt(since) {
  const t = sinceOf(since);
  if (t >= THROW_MS) return null;
  const p = t / THROW_MS;
  return { dy: 0 - (1 - (1 - p) ** 2) * 26, alpha: p < 0.6 ? 1 : 1 - (p - 0.6) / 0.4 };
}

/** A tick of light on the 0 dB line `since` ms on: its brightness, 0 once gone. */
export function tickAt(since) {
  const t = sinceOf(since);
  return t >= TICK_MS ? 0 : 1 - t / TICK_MS;
}

/** Whether a band's gain went through flat (0.5) between two values. */
export function crossedFlat(before, after) {
  if (!Number.isFinite(before) || !Number.isFinite(after) || before === after) return false;
  return (before - 0.5) * (after - 0.5) < 0 || (after === 0.5 && before !== 0.5);
}

// --- A filter ---------------------------------------------------------------------------------

/**
 * The part of the plot a filter cuts away, as spans of x in pixels: above a low-pass's cutoff,
 * below a high-pass's, both sides of a band-pass's band, a notch's band itself. `octavePx` is how
 * wide an octave is drawn.
 */
export function stopBands(filterType, cutoffPx, x0, w, octavePx) {
  const left = x0, right = x0 + w;
  const at = Math.max(left, Math.min(right, num(cutoffPx, left)));
  const half = Math.max(2, num(octavePx, w / 10));
  const span = (a, b) => ({ x: Math.max(left, a), w: Math.max(0, Math.min(right, b) - Math.max(left, a)) });
  const all = filterType === 'highpass' ? [span(left, at)]
    : filterType === 'bandpass' ? [span(left, at - half), span(at + half, right)]
      : filterType === 'notch' ? [span(at - half / 2, at + half / 2)]
        : [span(at, right)];
  return all.filter((band) => band.w > 0);
}

// --- A wave -----------------------------------------------------------------------------------

/** How far through a cycle a scrolled waveform has moved at `now`: 0..1, again and again. */
export function scrollPhase(now) {
  const u = Math.max(0, num(now, 0));
  return (u % SCROLL_MS) / SCROLL_MS;
}

/** How far across the plot a scan dot is at `now`: 0..1, again and again. */
export function scanPhase(now) {
  const u = Math.max(0, num(now, 0));
  return (u % SCAN_MS) / SCAN_MS;
}

/** How much the shading swells `since` ms after the level changed: 0 at rest, 1 as it changes. */
export function breathAt(since) {
  return Math.max(0, 1 - sinceOf(since) / BREATH_MS);
}
