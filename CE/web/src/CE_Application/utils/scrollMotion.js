/**
 * scrollMotion.js — the Scroll area's motion, as numbers: the Components showcase's forty-fifth part
 * (docs/design/component-presets.md, The Scroll area). Pure: the overlay (editor/ScrollMotion.svelte) asks it
 * where the content is drawn while it glides or springs back, how the bar's light and the readout fade, and
 * where a Demo has got to. Nothing here is a value sent: the Demo's and the glide's positions are drawn, and
 * only a hand (the wheel, the bar) or a binding moves the position that is sent.
 *
 *   - Content: gliding to where the wheel or the bar takes it, rather than jumping; springing back past an
 *     end the wheel pushes on; fading out at an edge with more past it.
 *   - Bar: the thumb lit while it scrolls; how far it has got, as a percentage in the corner; a chevron at
 *     the far edge saying there is more, until it is first scrolled.
 *   - The Demo: browsing it a view at a time and back, as a page key would (Browse), or drifting slowly end
 *     to end (Drift), in Preview only, drawn, never in an exported plug-in. Browse pushes on each end it
 *     reaches, so a Spring springs back there. A hand on it takes it over; two seconds after, it
 *     carries on from where the hand left it.
 */

export const SCROLL_DEMOS = Object.freeze(['off', 'browse', 'drift']);
export const SCROLL_DEMO_LABELS = Object.freeze({ off: 'Off', browse: 'Browse', drift: 'Drift' });

/** How long each thing takes (ms), and how far. */
export const GLIDE_TAU_MS = 70;
export const BOUNCE_MS = 520;
export const BOUNCE_PX = 18;
export const LIT_MS = 700;
export const BROWSE_STEP_MS = 1500;
export const DRIFT_MS = 7000;
export const DEMO_RESUME_MS = 2000;
export const FADE_PX = 22;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);

/** The motion settings of a ScrollArea section, each a known word or false. */
export function scrollMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    glide: on('glide'),
    bounce: on('bounce'),
    edgeFade: on('edgeFade'),
    thumbGlow: on('thumbGlow'),
    readout: on('readout'),
    hint: on('hint'),
    demo: SCROLL_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const SCROLL_MOTION_SWITCHES = Object.freeze(['glide', 'bounce', 'edgeFade', 'thumbGlow', 'readout', 'hint']);
/** Whether any of it is on: a scroll area with none of it draws as it always has. */
export function scrollMoves(motion) {
  return motion.demo !== 'off' || SCROLL_MOTION_SWITCHES.some((key) => motion[key]);
}

/** One step of the glide: from `drawn` toward `real`, `dt` ms on; there once within a third of a pixel. */
export function glideStep(drawn, real, dt) {
  const k = 1 - Math.exp(-Math.max(0, num(dt, 0)) / GLIDE_TAU_MS);
  const next = num(drawn, 0) + (num(real, 0) - num(drawn, 0)) * k;
  return Math.abs(next - real) < 0.33 ? real : next;
}

/** How far past the end the content is drawn `age` ms after the wheel pushed on it (px, toward `dir`). */
export function bounceAt(age, dir = 1) {
  const a = num(age, -1);
  if (a < 0 || a >= BOUNCE_MS) return 0;
  const out = 90;
  const p = a < out ? a / out : Math.exp(-(a - out) / 110) * Math.cos(((a - out) / (BOUNCE_MS - out)) * Math.PI * 0.5);
  return Math.sign(num(dir, 0)) * BOUNCE_PX * p;
}

/** The bar's light, or the readout, `age` ms after the last scroll (0..1): full, then fading. */
export function litAt(age, ms = LIT_MS) {
  const a = num(age, -1);
  if (a < 0 || a >= ms) return 0;
  return a < ms * 0.4 ? 1 : 1 - (a - ms * 0.4) / (ms * 0.6);
}

/** How far along it is, as words. */
export function scrollPercent(pos, min, max) {
  const span = num(max, 0) - num(min, 0);
  return `${span > 0 ? Math.round(clamp((num(pos, 0) - min) / span, 0, 1) * 100) : 0}%`;
}

/** Which edges have something past them, at `pos` along the axis (and the other's, for both). */
export function edgesWithMore(at, min, max) {
  const e = 0.5;
  return {
    top: num(at?.y, 0) > num(min?.y, 0) + e,
    bottom: num(at?.y, 0) < num(max?.y, 0) - e,
    left: num(at?.x, 0) > num(min?.x, 0) + e,
    right: num(at?.x, 0) < num(max?.x, 0) - e,
  };
}

/** A CSS mask fading the content at the edges that have more past them, or '' for none. */
export function fadeMask(edges, fade = FADE_PX) {
  const layers = [];
  const f = Math.max(1, num(fade, FADE_PX));
  if (edges.top || edges.bottom) {
    layers.push(`linear-gradient(to bottom, ${edges.top ? 'transparent 0px, black' : 'black 0px, black'} ${f}px, black calc(100% - ${f}px), ${edges.bottom ? 'transparent' : 'black'} 100%)`);
  }
  if (edges.left || edges.right) {
    layers.push(`linear-gradient(to right, ${edges.left ? 'transparent 0px, black' : 'black 0px, black'} ${f}px, black calc(100% - ${f}px), ${edges.right ? 'transparent' : 'black'} 100%)`);
  }
  return layers.join(', ');
}

/** Browse's stops along the axis: each end and a view's worth (less a little) between. */
export function browseStops(min, max, view) {
  const lo = num(min, 0);
  const hi = num(max, 0);
  if (hi - lo <= 0.5) return [lo];
  const step = Math.max(8, num(view, 0) * 0.8);
  const stops = [];
  for (let at = lo; at < hi - 0.5; at += step) stops.push(at);
  stops.push(hi);
  return stops;
}
/**
 * Browse `t` ms in, from the stop nearest `from`: down a stop each step, as a page key would take it, then up
 * again, end to end. It jumps; with Glide on, the content glides to each stop.
 */
export function browseAt(t, stops, from) {
  if (stops.length < 2) return stops[0] ?? 0;
  const ring = [...stops, ...stops.slice(1, -1).reverse()];
  let start = 0;
  stops.forEach((s, i) => { if (Math.abs(s - from) < Math.abs(stops[start] - from)) start = i; });
  const k = Math.floor(Math.max(0, num(t, 0)) / BROWSE_STEP_MS);
  return ring[(start + k) % ring.length];
}
/** Drift `t` ms in: slowly end to end and back, from where it was. */
export function driftAt(t, min, max, from) {
  const lo = num(min, 0);
  const hi = num(max, 0);
  if (hi - lo <= 0.5) return lo;
  const mid = (lo + hi) / 2;
  const amp = (hi - lo) / 2;
  const phase0 = Math.acos(clamp((mid - num(from, lo)) / amp, -1, 1));
  return mid - amp * Math.cos(phase0 + (2 * Math.PI * Math.max(0, num(t, 0))) / DRIFT_MS);
}

/** Whether the Demo plays: not while a hand is on it, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}
