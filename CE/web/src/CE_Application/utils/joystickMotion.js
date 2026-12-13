/**
 * joystickMotion.js — the XY pad's motion, as numbers (the Components showcase's XY pad,
 * docs/design/component-presets.md). Pure: no DOM, no stores. JoystickRenderer draws with it and the
 * preview surface tells it what the hand is doing; nothing here sends a value.
 *
 *   Puck     under the hand: it grows, a ring spreads from a touch, it glows while held, it stretches
 *            along a fast move, it settles with a small bounce as it comes to rest.
 *   Trail    behind it, by time rather than by count: a comet, a tapering ribbon, dots, echoes of the
 *            puck, ink that stays a while.
 *   Field    the pad: grid lines lit near the puck, a ripple across the grid from a touch, the
 *            quadrant it is in tinted, the pad drawn in as the panel opens.
 *   Corners  the four corner blends the pad sends (joystickWeights): each corner's mark grown by its
 *            share, the nearest one lit and its name thrown as it changes, the shares in per cent.
 *   Readout  X and Y beside the puck, on rulers at the edges, thrown as the hand lets go, and the
 *            axes named (the pad's own names, else what X and Y are bound to).
 *   Demo     in Preview only, never in a plug-in: the puck draws a circle, a figure eight or a
 *            scribble of its own, drawn and never sent; a hand takes over, and when it lets go the
 *            demo comes back after a pause, eased in from where the hand left the puck.
 */
import { joystickWeights, joystickAxis } from './joystickLayout.js';
import { isMidiControlBinding, midiControlLabel } from './midiControlBindings.js';

export const JOYSTICK_TRAIL_STYLES = Object.freeze(['line', 'comet', 'ribbon', 'dots', 'echo', 'ink']);
export const JOYSTICK_TRAIL_LABELS = Object.freeze({
  line: 'Line (by points)', comet: 'Comet', ribbon: 'Ribbon', dots: 'Dots', echo: 'Echo', ink: 'Ink',
});
export const JOYSTICK_DEMOS = Object.freeze(['off', 'circle', 'figure8', 'scribble']);
export const JOYSTICK_DEMO_LABELS = Object.freeze({ off: 'Off', circle: 'Circle', figure8: 'Figure eight', scribble: 'Scribble' });

/** How long a trail point shows, by style (ms). A line is the old trail: a count of points, no fade. */
export const TRAIL_MS = Object.freeze({ comet: 850, ribbon: 520, dots: 900, echo: 420, ink: 4000 });
/** The most points a drawn trail keeps, whatever its style. */
export const TRAIL_MAX_POINTS = 240;
export const DEMO_PERIOD_MS = 4200;
/** After a hand lets go, how long the demo waits before it takes the puck again, and how long it eases in. */
export const DEMO_RESUME_MS = 1500;
export const DEMO_BLEND_MS = 700;
export const RIPPLE_MS = 620;
export const GRID_RIPPLE_MS = 900;
export const SETTLE_MS = 420;
export const THROW_MS = 900;
export const GLOW_PERIOD_MS = 1400;
export const DRAW_ON_MS = 1000;
/** A puck that has not moved for this long is at rest: its stretch goes, and a settle may start. */
export const REST_MS = 60;

const clamp01 = (n) => (n < 0 ? 0 : n > 1 ? 1 : n);
const num = (v, f = 0) => { const n = Number(v); return Number.isFinite(n) ? n : f; };
const easeOut = (p) => 1 - (1 - clamp01(p)) ** 3;
const easeInOut = (p) => { const t = clamp01(p); return t < 0.5 ? 4 * t * t * t : 1 - (-2 * t + 2) ** 3 / 2; };

/** The pad's motion settings, read with their defaults: every one off. */
export function joystickMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    growHand: on('growHand'), touchRipple: on('touchRipple'), heldGlow: on('heldGlow'), stretch: on('stretch'), settle: on('settle'),
    trailStyle: JOYSTICK_TRAIL_STYLES.includes(cfg?.trailStyle) ? cfg.trailStyle : 'line',
    litGrid: on('litGrid'), gridRipple: on('gridRipple'), quadrantTint: on('quadrantTint'), drawOn: on('drawOn'),
    cornerWeights: on('cornerWeights'), nearestCorner: on('nearestCorner'), blendReadout: on('blendReadout'),
    coordinates: on('coordinates'), rulers: on('rulers'), throwValues: on('throwValues'), axisNames: on('axisNames'),
    demo: JOYSTICK_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}

/** Whether any of it is on: a pad with none draws exactly as it did. */
export function joystickMoves(motion) {
  return Object.entries(motion).some(([key, value]) => (key === 'trailStyle' ? value !== 'line' : key === 'demo' ? value !== 'off' : value === true));
}

// --- The demo -------------------------------------------------------------------------------------

/**
 * Where the demo puts the puck `t` ms in: a circle, a figure eight (a Lissajous figure, one to two),
 * or a scribble (sines that never repeat). Always inside 0.1..0.9, so the puck stays on the pad.
 */
export function demoPosition(kind, t, period = DEMO_PERIOD_MS) {
  const a = (num(t) / Math.max(1, period)) * Math.PI * 2;
  if (kind === 'circle') return { x: 0.5 + 0.32 * Math.cos(a), y: 0.5 + 0.32 * Math.sin(a) };
  if (kind === 'figure8') return { x: 0.5 + 0.36 * Math.sin(a), y: 0.5 + 0.3 * Math.sin(2 * a) };
  if (kind === 'scribble') {
    return {
      x: 0.5 + 0.2 * Math.sin(1.3 * a + 0.5) + 0.12 * Math.sin(3.1 * a + 1.7) + 0.06 * Math.sin(5.3 * a + 0.2),
      y: 0.5 + 0.2 * Math.sin(1.7 * a + 2.1) + 0.12 * Math.sin(2.9 * a + 0.4) + 0.06 * Math.sin(4.7 * a + 2.6),
    };
  }
  return null;
}

/**
 * Where the demo shows the puck now, or null when it does not (no demo, a hand on it, or a hand let go
 * of it less than DEMO_RESUME_MS ago). `since` is when the demo began; `from` where the puck was when
 * the hand let go, which the demo eases out of over DEMO_BLEND_MS.
 */
export function demoShown(kind, now, since, { held = false, releasedAt = -1, from = null } = {}) {
  if (!JOYSTICK_DEMOS.includes(kind) || kind === 'off' || held) return null;
  const path = demoPosition(kind, now - since);
  if (releasedAt < 0 || !from) return path;
  const back = now - releasedAt - DEMO_RESUME_MS;
  if (back < 0) return null;
  if (back >= DEMO_BLEND_MS) return path;
  const p = easeInOut(back / DEMO_BLEND_MS);
  return { x: from.x + (path.x - from.x) * p, y: from.y + (path.y - from.y) * p };
}

// --- The trail ------------------------------------------------------------------------------------

/** A trail point's strength, 1 just drawn to 0 gone, `age` ms after it was drawn, for a style. */
export function trailAlpha(style, age) {
  const life = TRAIL_MS[style];
  if (!life) return 1;
  const p = clamp01(num(age) / life);
  return style === 'ink' ? 1 - p * p : 1 - p;
}

/** A drawn trail with a new point: points older than the style keeps are dropped, at most TRAIL_MAX_POINTS. */
export function trailWith(points, point, style) {
  const life = TRAIL_MS[style] ?? 0;
  const kept = (Array.isArray(points) ? points : []).filter((p) => point.t - p.t <= life);
  const last = kept[kept.length - 1];
  if (last && last.x === point.x && last.y === point.y) return kept;
  kept.push(point);
  return kept.length > TRAIL_MAX_POINTS ? kept.slice(-TRAIL_MAX_POINTS) : kept;
}

/** The points of a trail still showing at `now`, each with its strength, oldest first. */
export function trailShown(points, style, now) {
  return (Array.isArray(points) ? points : [])
    .map((p) => ({ x: p.x, y: p.y, a: trailAlpha(style, now - p.t) }))
    .filter((p) => p.a > 0.01);
}

/** A trail segment's width and opacity, for the style, where it ends at strength `a`. */
export function trailSegmentLook(style, a, puckR) {
  const w = style === 'ribbon' ? Math.max(0.5, puckR * 1.6 * a) : style === 'comet' ? 1 + 3 * a : 2.2;
  const o = style === 'ribbon' ? 0.35 + 0.5 * a : style === 'comet' ? a : 0.9 * a;
  return { w, o };
}

/** How many steps of opacity a drawn trail fades through (trailRibbons). */
export const TRAIL_LEVELS = 6;

/**
 * A comet, ribbon or ink trail as a few filled outlines instead of a line a segment: `[{ level, d,
 * opacity }]`, at most TRAIL_LEVELS, oldest first. The outline tapers exactly as the segments did
 * (each point as wide as the segment ending there); the opacity steps through TRAIL_LEVELS levels,
 * each run of segments at one level being one outline. Neighbouring outlines share their edge, so
 * none overlaps another and nothing is drawn twice.
 *
 * WHY. A line a segment was about 48 lines rewritten every frame, six attributes each, the trail's
 * group rebuilt as it slid: 40,000 attribute writes in two seconds on the Reactor at rest, and in
 * WebKitGTK hiding the field alone took it from 18 to 25 frames a second (animation-performance.md,
 * item 3). An outline a level is one `d` a frame, and its fill stays put.
 *
 * `points` are in pixels, oldest first, each with its strength `a` (trailShown, then joyToPx).
 */
export function trailRibbons(points, style, puckR, levels = TRAIL_LEVELS) {
  const n = Array.isArray(points) ? points.length : 0;
  if (n < 2) return [];
  const half = points.map((_, i) => trailSegmentLook(style, points[Math.max(1, i)].a, puckR).w / 2);
  const left = new Array(n);
  const right = new Array(n);
  let nx = 0;
  let ny = -1;
  for (let i = 0; i < n; i += 1) {
    const a = points[Math.max(0, i - 1)];
    const b = points[Math.min(n - 1, i + 1)];
    const dx = b.px - a.px;
    const dy = b.py - a.py;
    const len = Math.hypot(dx, dy);
    // A point where the trail stood still or doubled back keeps the last good direction.
    if (len > 1e-6) { nx = -dy / len; ny = dx / len; }
    const p = points[i];
    left[i] = [p.px + nx * half[i], p.py + ny * half[i]];
    right[i] = [p.px - nx * half[i], p.py - ny * half[i]];
  }
  const levelOf = (a) => Math.max(0, Math.min(levels - 1, Math.floor(a * levels)));
  const fmt = ([x, y]) => `${x.toFixed(1)},${y.toFixed(1)}`;
  const runs = [];
  let start = 1;
  for (let i = 1; i <= n; i += 1) {
    if (i < n && levelOf(points[i].a) === levelOf(points[start].a)) continue;
    // Segments start..i-1 (each from point k-1 to k) are one level: points start-1 to i-1.
    const level = levelOf(points[start].a);
    const along = [];
    for (let k = start - 1; k <= i - 1; k += 1) along.push(left[k]);
    for (let k = i - 1; k >= start - 1; k -= 1) along.push(right[k]);
    runs.push({ level, d: `M${along.map(fmt).join('L')}Z`, opacity: trailSegmentLook(style, (level + 0.5) / levels, puckR).o });
    start = i;
  }
  return runs;
}

/** The trail every `everyMs` (echoes, dots), so they are spaced out rather than a smear; oldest first. */
export function echoesOf(points, now, everyMs = 70) {
  const out = [];
  let next = Infinity;
  for (let i = (points?.length ?? 0) - 1; i >= 0; i -= 1) {
    const p = points[i];
    const age = now - p.t;
    if (age < everyMs * 0.5) continue;
    if (p.t <= next) { out.push(p); next = p.t - everyMs; }
  }
  return out.reverse();
}

/** Points ({px, py}) at least `distance` apart, walking back from the newest; oldest first. */
export function spacedBy(points, distance) {
  const out = [];
  let last = null;
  for (let i = (points?.length ?? 0) - 1; i >= 0; i -= 1) {
    const p = points[i];
    if (last && Math.hypot(p.px - last.px, p.py - last.py) < distance) continue;
    out.push(p);
    last = p;
  }
  return out.reverse();
}

// --- The puck ------------------------------------------------------------------------------------

/** Pad widths per second, from the last two samples of where the puck was drawn ({x, y, t}). */
export function velocityOf(samples) {
  if (!Array.isArray(samples) || samples.length < 2) return { vx: 0, vy: 0 };
  const a = samples[0];
  const b = samples[samples.length - 1];
  const dt = (b.t - a.t) / 1000;
  if (dt <= 0) return { vx: 0, vy: 0 };
  return { vx: (b.x - a.x) / dt, vy: (b.y - a.y) / dt };
}

/**
 * How a puck moving at (vx, vy) pad widths a second is stretched: `along` its motion, up to 1.45×,
 * `across` it so its area holds, and the motion's angle on screen in degrees (y is up on the pad).
 */
export function stretchOf(vx, vy) {
  const speed = Math.hypot(num(vx), num(vy));
  if (speed < 0.05) return { along: 1, across: 1, angle: 0 };
  const along = 1 + Math.min(0.45, speed * 0.14);
  return { along, across: 1 / Math.sqrt(along), angle: (Math.atan2(-num(vy), num(vx)) * 180) / Math.PI };
}

/** The puck's scale `t` ms after it comes to rest: up, a little under, and still by SETTLE_MS. */
export function settleScale(t) {
  const p = num(t) / SETTLE_MS;
  if (p <= 0 || p >= 1) return 1;
  return 1 + 0.2 * Math.sin(p * Math.PI * 2) * (1 - p) ** 2;
}

/** A ring `t` ms after a touch: its radius (0 to `reach`) and how strongly it shows, or null once gone. */
export function rippleAt(t, reach, ms = RIPPLE_MS) {
  const p = num(t) / ms;
  if (p < 0 || p >= 1) return null;
  return { r: reach * easeOut(p), a: (1 - p) ** 1.5 };
}

/** The held glow's strength `t` ms after the hand took the puck: a slow breath between 0.6 and 1. */
export function glowPulse(t) {
  return 0.8 + 0.2 * Math.sin((num(t) / GLOW_PERIOD_MS) * Math.PI * 2);
}

// --- The field -----------------------------------------------------------------------------------

/** How strongly a grid line `distance` px from the puck is lit (1 under it, falling away over `reach`). */
export function gridGlow(distance, reach) {
  const d = num(distance) / Math.max(1, num(reach, 1));
  return Math.exp(-d * d);
}

/** The quadrant the puck is in, which is also the corner its blend leans to most. */
export function quadrantOf(pos) {
  const x = num(pos?.x, 0.5);
  const y = num(pos?.y, 0.5);
  return y >= 0.5 ? (x < 0.5 ? 'tl' : 'tr') : (x < 0.5 ? 'bl' : 'br');
}

/**
 * How far each part of the pad is drawn `t` ms after the panel opened (0..1 each): its frame, then
 * its grid line by line, the crosshair, and last the puck popping in.
 */
export function drawOnAt(t, gridLines = 0) {
  const p = num(t) / DRAW_ON_MS;
  const span = (from, to) => clamp01((p - from) / (to - from));
  const lines = Array.from({ length: Math.max(0, gridLines) }, (_, i) => {
    const start = 0.2 + (0.4 * i) / Math.max(1, gridLines);
    return easeOut(span(start, start + 0.25));
  });
  return { frame: easeOut(span(0, 0.35)), lines, cross: easeOut(span(0.55, 0.8)), puck: span(0.75, 1) };
}

/** The pop the puck makes as it is drawn on: a scale that overshoots a little before it settles. */
export function popScale(p) {
  const t = clamp01(p);
  if (t >= 1) return 1;
  return easeOut(t) * (1 + 0.25 * Math.sin(t * Math.PI));
}

// --- Corners and readouts --------------------------------------------------------------------------

/** The four corner blends the pad sends for a position (tl, tr, bl, br; together 1). */
export const cornerWeights = (pos) => joystickWeights(num(pos?.x, 0.5), num(pos?.y, 0.5));

/** A blend as the corner shows it: a whole per cent. */
export const blendText = (w) => `${Math.round(clamp01(num(w)) * 100)}%`;

/** An axis as its port sends it: −1.00 to +1.00 when bipolar, else 0 to 100%. */
export function axisText(v, bipolar = true) {
  if (!bipolar) return `${Math.round(joystickAxis(v, false) * 100)}%`;
  const n = joystickAxis(v, true);
  const s = Math.abs(n).toFixed(2);
  return n > 0.004 ? `+${s}` : n < -0.004 ? `−${s}` : s;
}

/** What thrown values say: both axes, named. */
export const valuesText = (pos, bipolar, names = ['X', 'Y']) => `${names[0]} ${axisText(pos.x, bipolar)}  ·  ${names[1]} ${axisText(pos.y, bipolar)}`;

/** A word thrown `t` ms ago: how far it has risen (px) and how strongly it shows, or null once gone. */
export function thrownAt(t, rise = 22, ms = THROW_MS) {
  const p = num(t) / ms;
  if (p < 0 || p >= 1) return null;
  return { dy: -rise * easeOut(p), a: p < 0.6 ? 1 : 1 - (p - 0.6) / 0.4 };
}

const words = (id) => String(id ?? '').replace(/[_-]+/g, ' ').replace(/([a-z])([A-Z])/g, '$1 $2').trim();

/**
 * The axes' names: the pad's own (Joystick.xName / yName) where it has them, else what its X and Y
 * ports are bound to on the Device tab (the synth parameter, or the MIDI message), else X and Y.
 */
export function axisNames(control) {
  const j = control?._children?.Joystick ?? {};
  const section = control?._children?.DeviceBindings;
  const bindings = section?.enabled === false ? [] : (Array.isArray(section?.bindings) ? section.bindings : []);
  const bound = (port) => {
    const b = bindings.find((binding) => String(binding?.port ?? '') === port);
    if (!b) return '';
    if (b.parameterId) return words(b.parameterId);
    return isMidiControlBinding(b) ? midiControlLabel(b) : '';
  };
  const own = (v) => String(v ?? '').trim();
  return [own(j.xName) || bound('x') || 'X', own(j.yName) || bound('y') || 'Y'];
}
