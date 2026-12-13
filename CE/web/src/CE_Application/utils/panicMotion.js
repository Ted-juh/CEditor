/**
 * panicMotion.js — the Panic button's motion, as numbers: the Components showcase's thirty-fourth part
 * (docs/design/component-presets.md, The Panic). Pure: the renderer (editor/PanicRenderer.svelte) asks it
 * where the hazard stripes are, how the beacon glows, when a Demo's hand presses, and how a shockwave, a
 * sweep across the channels or the sent tick looks some time after a press; nothing here is a message sent.
 *
 *   - Alarm: hazard stripes running round the border; a beacon glowing slowly, armed; a tick for each of
 *     the sixteen channels round the face, lit for those it will silence.
 *   - Fire: a shockwave spreading from the button as it fires; the channels' ticks lit one after another as
 *     it sends to each; a tick and "sent" shown after, fading.
 *   - The Demo: a fire drill, the button pressed every few seconds by a hand drawn as one, in Preview only,
 *     never a message sent, never in an exported plug-in; a real press takes it over.
 */

export const PANIC_DEMOS = Object.freeze(['off', 'drill']);
export const PANIC_DEMO_LABELS = Object.freeze({ off: 'Off', drill: 'Drill' });

/** How long each thing lasts (ms). */
export const SHOCK_MS = 700;
export const SWEEP_MS = 480;
export const SENT_MS = 1400;
export const FLASH_MS = 420;
/** How long after a real press before the Demo drills again. */
export const DEMO_RESUME_MS = 2000;
/** The Drill demo: a press every DRILL_MS, the hand reaching REACH_MS before it. */
export const DRILL_MS = 3200;
export const REACH_MS = 500;
/** The beacon's slow glow, round in this long. */
export const BEACON_MS = 2400;
/** The hazard stripes' run round the border, a stripe's width in this long. */
export const HAZARD_MS = 900;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Panic section, each a known word or false. */
export function panicMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    hazard: on('hazard'),
    beacon: on('beacon'),
    scopeTicks: on('scopeTicks'),
    shockwave: on('shockwave'),
    channelSweep: on('channelSweep'),
    sentTick: on('sentTick'),
    demo: PANIC_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const PANIC_MOTION_SWITCHES = Object.freeze(['hazard', 'beacon', 'scopeTicks', 'shockwave', 'channelSweep', 'sentTick']);
/** Whether any of it is on: a panic button with none of it draws as it always has. */
export function panicMoves(motion) {
  return motion.demo !== 'off' || PANIC_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/**
 * The Drill demo `t` ms in: when the last press was (ms into the Demo, or -1 before the first), and the
 * hand: how near the button it is (0 away, 1 on it).
 */
export function drillAt(t) {
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor((ms + REACH_MS) / DRILL_MS);
  const lastPress = k >= 1 ? k * DRILL_MS - REACH_MS : -1;
  const nextPress = (k + 1) * DRILL_MS - REACH_MS;
  const reach = nextPress - ms <= REACH_MS ? 1 - (nextPress - ms) / REACH_MS : 0;
  const onIt = lastPress >= 0 && ms - lastPress < 160;
  return { lastPress, hand: onIt ? 1 : easeOut(Math.max(0, reach)), pressing: onIt };
}

/** Whether the Demo drills: not while the button is pressed for real, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Alarm ----------------------------------------------------------------------------------------------

/** How far the hazard stripes have run `t` ms in (0..1 of a stripe's width). */
export function hazardOffset(t) {
  return (Math.max(0, num(t, 0)) % HAZARD_MS) / HAZARD_MS;
}
/** The beacon's glow `t` ms in (0..1): a slow swell and fall. */
export function beaconAt(t) {
  return 0.5 - 0.5 * Math.cos((2 * Math.PI * Math.max(0, num(t, 0))) / BEACON_MS);
}
/** The channels it reaches, as 16 flags (1-based channel k at index k - 1). */
export function scopeOf(scope, channel) {
  if (String(scope) === 'channel') {
    const ch = Math.max(1, Math.min(16, Math.round(num(channel, 1))));
    return Array.from({ length: 16 }, (_, i) => i + 1 === ch);
  }
  return Array.from({ length: 16 }, () => true);
}

// --- Fire -----------------------------------------------------------------------------------------------

/** A shockwave `age` ms after a press: `{ grow, a }` (grow 0..1), or null once gone. */
export function shockAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= SHOCK_MS) return null;
  const p = a / SHOCK_MS;
  return { grow: easeOut(p), a: (1 - p) ** 1.6 };
}
/** How far the sweep across the channels has gone `age` ms after a press (0..16 ticks), or -1 when done. */
export function sweepAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= SWEEP_MS + 240) return -1;
  return Math.min(16, (a / SWEEP_MS) * 16);
}
/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** The sent tick `age` ms after a press: its opacity (0..1), held then fading. */
export function sentAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= SENT_MS) return 0;
  return a < SENT_MS * 0.6 ? 1 : 1 - (a - SENT_MS * 0.6) / (SENT_MS * 0.4);
}
