/**
 * chordArpMotion.js — the Chord Pad's and the Arp's motion, as numbers: the Components showcase's
 * fifteenth part (docs/design/component-presets.md, The Chord Pad and Arp). Pure: the renderers
 * (editor/ChordPadRenderer.svelte, editor/ArpRenderer.svelte) ask it how a chord or a step looks some
 * time after it played, and what a Demo plays when; nothing here is a note or a message.
 *
 *   - A chord: its pad blooms as it is held, the piano strip's keys light one by one in the order the
 *     chord is voiced, a needle in the wheel's hub turns to it, lines run from its pad to its keys;
 *     its name or its numeral thrown up.
 *   - A step of the Arp: the head glides to it, the steps just played fade behind it (a comet), its
 *     cell pops, its note is lit for as long as its gate holds; the note's name thrown up.
 *   - The Demos: the Chord Pad plays a progression (I–V–vi–IV in a major key, i–♭VI–♭III–♭VII in a
 *     minor one) a bar a chord; the Arp walks its notes at its rate. Drawn and never sent, never in an
 *     exported plug-in; a hand takes the Chord Pad's over, and the Arp's real Run takes its place.
 */
export const CHORD_DEMOS = Object.freeze(['off', 'progression']);
export const CHORD_DEMO_LABELS = Object.freeze({ off: 'Off', progression: 'Progression' });
export const ARP_DEMOS = Object.freeze(['off', 'walk']);
export const ARP_DEMO_LABELS = Object.freeze({ off: 'Off', walk: 'Walk' });

/** How long each thing lasts (ms). */
export const BLOOM_MS = 560;
/** Between one key of a strummed chord lighting and the next, at the least (a block chord's strum is 0). */
export const STRUM_STEP_MS = 70;
export const KEY_FLASH_MS = 260;
export const NEEDLE_MS = 420;
export const LINES_MS = 320;
export const THROW_MS = 760;
export const COMET_STEPS = 4;
export const POP_MS = 240;
export const GLIDE_MS = 120;
export const GLIDE_SHARE = 0.6;
/** How long after a hand last let go before the Chord Pad's Demo plays again. */
export const DEMO_RESUME_MS = 2000;
/** The progression's tempo: a chord a bar of four at this many beats a minute. */
export const PROGRESSION_BPM = 96;

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const easeOut = (t) => 1 - (1 - t) ** 3;

// --- The Chord Pad ---------------------------------------------------------------------------------

/** The motion settings of a ChordPad section, each a known word or false. */
export function chordMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    bloom: on('bloom'),
    strumLight: on('strumLight'),
    needle: on('needle'),
    voiceLines: on('voiceLines'),
    chordThrown: on('chordThrown'),
    romanThrown: on('romanThrown'),
    demo: CHORD_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const CHORD_MOTION_SWITCHES = Object.freeze(['bloom', 'strumLight', 'needle', 'voiceLines', 'chordThrown', 'romanThrown']);
/** Whether any of it is on: a pad with none of it draws as it always has. */
export function chordMoves(motion) {
  return motion.demo !== 'off' || CHORD_MOTION_SWITCHES.some((key) => motion[key]);
}

/** A held chord's bloom, `age` ms after it was taken: the ring's reach (0..1) and strength, or null. */
export function bloomAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= BLOOM_MS) return null;
  const p = a / BLOOM_MS;
  return { reach: easeOut(p), alpha: 0.8 * (1 - p) ** 1.5 };
}

/**
 * A strummed chord's key `index` (of `count`, low to high), `age` ms after the chord was taken: whether
 * it has lit yet, and the flash it lit with (0..1). The keys come one each `strumMs` (the pad's own
 * strum, or STRUM_STEP_MS for a block chord, so the order shows).
 */
export function strumKeyAt(age, index, strumMs = 0) {
  const step = Math.max(STRUM_STEP_MS, num(strumMs, 0));
  const since = num(age, -1) - Math.max(0, Math.round(num(index, 0))) * step;
  if (since < 0) return { lit: false, flash: 0 };
  return { lit: true, flash: since < KEY_FLASH_MS ? (1 - since / KEY_FLASH_MS) ** 2 : 0 };
}

/** Where the hub's needle points for a chord at slot `index` of twelve (degrees, 0 is up, clockwise). */
export function needleAngle(index) {
  return (((Math.round(num(index, 0)) % 12) + 12) % 12) * 30;
}

/** The needle's angle `age` ms after it set off from `from` towards `to`, the short way round. */
export function needleAt(from, to, age) {
  const a = num(from, 0);
  let d = ((num(to, 0) - a) % 360 + 540) % 360 - 180;
  if (d === -180) d = 180;
  return a + d * easeOut(clamp01(num(age, NEEDLE_MS) / NEEDLE_MS));
}

/** How drawn the lines from a held pad to its keys are `age` ms after it was taken (0..1). */
export function linesAt(age) {
  return easeOut(clamp01(num(age, 0) / LINES_MS));
}

/** The chords of the Demo's progression, by numeral: a major key's, or a minor one's. */
export function progressionNumerals(scale = 'major') {
  return String(scale).includes('minor') || ['dorian', 'phrygian', 'aeolian', 'locrian'].includes(String(scale))
    ? ['i', '♭VI', '♭III', '♭VII']
    : ['I', 'V', 'vi', 'IV'];
}

/**
 * The pads the progression holds, in order, from the pad's chords (`{ id, roman, inKey }`): each
 * numeral's chord, or, where a numeral is not on the pad, the in-key chords in turn.
 */
export function progressionPads(chords = [], scale = 'major') {
  const inKey = chords.filter((c) => c.inKey !== false);
  const fallback = inKey.length ? inKey : chords;
  return progressionNumerals(scale).map((roman, i) => chords.find((c) => c.roman === roman) ?? fallback[i % Math.max(1, fallback.length)]).filter(Boolean);
}

/** How long one chord of the progression lasts (ms): a bar of four. */
export function progressionBarMs() {
  return (60000 / PROGRESSION_BPM) * 4;
}

/**
 * Which of the progression's chords the Demo holds `t` ms after it began (0..3), or -1 between them: each
 * is held for most of its bar and let go just before the next, as a hand would.
 */
export function progressionAt(t, count = 4) {
  const bar = progressionBarMs();
  const n = Math.max(1, Math.round(num(count, 4)));
  const at = Math.max(0, num(t, 0));
  const i = Math.floor(at / bar) % n;
  return at % bar < bar * 0.86 ? i : -1;
}

/** Whether the Chord Pad's Demo plays: not while a pad is held, nor for a while after a hand let go. */
export function chordDemoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- The Arp -----------------------------------------------------------------------------------------

/** The motion settings of an Arp section, each a known word or false. */
export function arpMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    glide: on('glide'),
    comet: on('comet'),
    stepPop: on('stepPop'),
    gateLight: on('gateLight'),
    noteThrown: on('noteThrown'),
    demo: ARP_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const ARP_MOTION_SWITCHES = Object.freeze(['glide', 'comet', 'stepPop', 'gateLight', 'noteThrown']);
/** Whether any of it is on: an arp with none of it draws as it always has. */
export function arpMoves(motion) {
  return motion.demo !== 'off' || ARP_MOTION_SWITCHES.some((key) => motion[key]);
}

/** The Demo's head `t` ms after it began, walking `length` cells at `rate` steps a second: `{ step, count }`. */
export function arpDemoStepAt(t, length, rate = 6) {
  const n = Math.max(1, Math.round(num(length, 1)));
  const per = 1000 / Math.max(0.1, num(rate, 6));
  const count = Math.floor(Math.max(0, num(t, 0)) / per);
  return { step: count % n, count };
}

/** Where the head is drawn, in cells (a fraction while it glides): from `from` to `to`, `since` ms after it moved. */
export function arpGlideAt(from, to, since, interval) {
  if (from === null || from === undefined || from < 0 || Math.abs(to - from) !== 1) return to;
  const ms = Math.min(GLIDE_MS, Math.max(1, num(interval, 160)) * GLIDE_SHARE);
  return from + (to - from) * easeOut(clamp01(num(since, 0) / ms));
}

/** How bright a step played `age` ms ago is in the comet's tail (0..1), the steps `interval` apart. */
export function arpCometAlpha(age, interval) {
  const steps = num(age, 0) / Math.max(1, num(interval, 160));
  return steps <= 0 ? 1 : clamp01(1 - steps / COMET_STEPS);
}

/** How much bigger the head's cell is drawn `age` ms after its step played (1 at rest). */
export function arpPopAt(age) {
  const a = num(age, -1);
  if (a < 0 || a >= POP_MS) return 1;
  const p = a / POP_MS;
  return 1 + 0.22 * Math.sin(Math.PI * p) * (1 - 0.3 * p);
}

/** How lit the playing note is `age` ms into its step, its gate `gate` of the step `interval` ms (0..1). */
export function gateLightAt(age, interval, gate = 0.6) {
  const a = num(age, -1);
  const held = Math.max(20, Math.max(1, num(interval, 160)) * clamp01(num(gate, 0.6)));
  if (a < 0) return 0;
  if (a < held) return 1;
  return clamp01(1 - (a - held) / 120);
}

/** A word thrown up: `{ dy, a }` `age` ms after, risen `rise` px, or null once gone. */
export function thrownAt(age, rise = 20) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}
