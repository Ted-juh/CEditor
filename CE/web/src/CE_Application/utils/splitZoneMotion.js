/**
 * splitZoneMotion.js — the Zone Splitter's motion, as numbers: the Components showcase's thirty-first part
 * (docs/design/component-presets.md, The Split Zone). Pure: the renderer (editor/SplitZoneRenderer.svelte)
 * asks it what a Demo plays or where it drags the split, and how a flash or a thrown channel looks some
 * time after; nothing here is a note sent.
 *
 *   - Route: a line from each key played up to the zone that took it; the zone's band flashing as it
 *     takes a note; its channel and transposition thrown up; the key the transposed note lands on marked.
 *   - Zones: the split points marked in the band strip; each zone's keys tinted its colour; each band
 *     counting the notes it is playing.
 *   - The Demo: a hand drawn as one playing across the zones, each in turn (play), or dragging the split
 *     point between two zones that meet back and forth (split), in Preview only, never a note sent, never
 *     in an exported plug-in; a key pressed or a split point grabbed takes it over.
 */

export const SPLIT_DEMOS = Object.freeze(['off', 'play', 'split']);
export const SPLIT_DEMO_LABELS = Object.freeze({ off: 'Off', play: 'Play', split: 'Split' });

/** How long each thing lasts (ms). */
export const FLASH_MS = 420;
export const THROW_MS = 900;
/** How long after a hand last let go before the Demo plays again. */
export const DEMO_RESUME_MS = 2000;
/** The Play demo: a note every NOTE_MS, held HOLD_MS, round the zones in turn. */
export const NOTE_MS = 520;
export const HOLD_MS = 400;
/** Where in its zone each of the Play demo's notes falls, as a share of the zone's span, round again. */
export const PLAY_SHAPE = Object.freeze([0.15, 0.4, 0.3, 0.6, 0.5, 0.8, 0.25, 0.7]);
/** The Split demo: the split point swung this many semitones either side, round in SPLIT_MS. */
export const SPLIT_REACH = 6;
export const SPLIT_MS = 4400;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a SplitZone section, each a known word or false. */
export function splitMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    routeLines: on('routeLines'),
    bandFlash: on('bandFlash'),
    channelThrown: on('channelThrown'),
    landing: on('landing'),
    edgeMarks: on('edgeMarks'),
    zoneTint: on('zoneTint'),
    bandCounts: on('bandCounts'),
    demo: SPLIT_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const SPLIT_MOTION_SWITCHES = Object.freeze(['routeLines', 'bandFlash', 'channelThrown', 'landing', 'edgeMarks', 'zoneTint', 'bandCounts']);
/** Whether any of it is on: a splitter with none of it draws as it always has. */
export function splitMoves(motion) {
  return motion.demo !== 'off' || SPLIT_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/**
 * The Play demo `t` ms in, over the enabled `zones` (each `{ lowNote, highNote }`): the note held now (or
 * null between notes), which zone it was played in, and when it began (ms into the Demo).
 */
export function playDemoAt(t, zones = []) {
  const live = zones.filter((z) => z && z.enabled !== false && num(z.highNote, -1) >= num(z.lowNote, 0));
  if (!live.length) return { note: null, zone: -1, at: 0 };
  const ms = Math.max(0, num(t, 0));
  const k = Math.floor(ms / NOTE_MS);
  const z = live[k % live.length];
  const share = PLAY_SHAPE[Math.floor(k / live.length) % PLAY_SHAPE.length];
  const note = Math.round(num(z.lowNote, 0) + share * (num(z.highNote, 0) - num(z.lowNote, 0)));
  return { note: ms - k * NOTE_MS < HOLD_MS ? note : null, zone: zones.indexOf(z), at: k * NOTE_MS };
}

/** The Split demo's shift (semitones) `t` ms in: the split swung either side and back. */
export function splitShiftAt(t) {
  return Math.round(SPLIT_REACH * Math.sin((2 * Math.PI * Math.max(0, num(t, 0))) / SPLIT_MS));
}
/**
 * The zones with every split point (one zone ending where the next begins) moved `shift` semitones, kept
 * at least a note wide; and where each moved split now is (the note it falls on, the lower zone's top).
 */
export function shiftedSplits(zones = [], shift = 0) {
  const out = zones.map((z) => ({ ...z }));
  const edges = [];
  for (let i = 0; i < out.length; i += 1) {
    for (let j = 0; j < out.length; j += 1) {
      if (i === j) continue;
      const a = zones[i];
      const b = zones[j];
      if (Math.round(num(a.highNote, -99)) + 1 !== Math.round(num(b.lowNote, -99))) continue;
      const top = Math.max(num(a.lowNote, 0), Math.min(num(b.highNote, 127) - 1, num(a.highNote, 0) + Math.round(num(shift, 0))));
      out[i].highNote = top;
      out[j].lowNote = top + 1;
      edges.push(top);
    }
  }
  return { zones: out, edges };
}

/** Whether the Demo plays: not while a key is down or a split point held, nor a while after. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Route ----------------------------------------------------------------------------------------------

/** A flash `age` ms after (0..1), over `ms`. */
export function flashAt(age, ms = FLASH_MS) {
  const a = num(age, -1);
  return a < 0 || a >= ms ? 0 : (1 - a / ms) ** 2;
}
/** A word thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 14) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}
/** What a zone sends a note as, written short: its channel and how far it transposes ("ch2 −12"). */
export function routeText(zone) {
  const t = Math.round(num(zone?.transpose, 0));
  return `ch${Math.round(num(zone?.channel, 1))}${t ? (t > 0 ? ` +${t}` : ` −${Math.abs(t)}`) : ''}`;
}
/** The note a played note lands on in a zone, or null when it falls off the keyboard drawn. */
export function landingNote(zone, note, lowNote, highNote) {
  const n = Math.round(num(note, 0)) + Math.round(num(zone?.transpose, 0));
  return n >= num(lowNote, 0) && n <= num(highNote, 127) && Math.round(num(zone?.transpose, 0)) !== 0 ? n : null;
}

// --- Zones ----------------------------------------------------------------------------------------------

/** The split points of a set of zones: each note a zone ends on where the next begins, once. */
export function splitPoints(zones = []) {
  const out = new Set();
  for (const a of zones) for (const b of zones) if (a !== b && Math.round(num(a.highNote, -99)) + 1 === Math.round(num(b.lowNote, -99))) out.add(Math.round(num(a.highNote, 0)));
  return [...out].sort((x, y) => x - y);
}
