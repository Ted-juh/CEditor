/**
 * harmoniserMotion.js — the Harmoniser's motion, as numbers: the Components showcase's thirtieth part
 * (docs/design/component-presets.md, The Harmoniser). Pure: the renderer (editor/HarmoniserRenderer.svelte)
 * asks it what a Demo plays, how each added note blooms from the one played, what an interval is called,
 * and how a released chord fades; nothing here is a note sent.
 *
 *   - Chord: the added notes blooming out from the one played; arcs from the played key to each added
 *     one; the chord's name thrown up as it changes; each added key marked with its interval.
 *   - Keys: the sounding keys glowing; a released chord fading rather than snapping off; each sounding
 *     key's note name at its foot.
 *   - The Demo: a melody played by a hand drawn as one and harmonised (melody), or the scale walked up and
 *     down a degree at a time, each degree's chord shown (scale), in Preview only, never a note sent,
 *     never in an exported plug-in; a key pressed, by a hand or a keyboard, takes it over.
 */

export const HARMONISER_DEMOS = Object.freeze(['off', 'melody', 'scale']);
export const HARMONISER_DEMO_LABELS = Object.freeze({ off: 'Off', melody: 'Melody', scale: 'Scale' });

/** How long each thing lasts (ms). */
export const BLOOM_MS = 380;
export const BLOOM_STAGGER_MS = 45;
export const THROW_MS = 900;
export const RELEASE_MS = 420;
/** How long after a key was let go before the Demo plays again. */
export const DEMO_RESUME_MS = 2000;
/** The Melody demo: each note held NOTE_MS, then a breath of GAP_MS. */
export const NOTE_MS = 620;
export const GAP_MS = 140;
/** The Scale demo: each degree held DEGREE_MS. */
export const DEGREE_MS = 700;
/** The melody the Demo plays, in scale degrees from the tonic (7 = the octave). */
export const DEMO_MELODY = Object.freeze([0, 2, 4, 3, 1, 4, 5, 4, 2, 0, 3, 1, 6, 7]);

const num = (v, fallback = 0) => (Number.isFinite(Number(v)) ? Number(v) : fallback);
const easeOut = (t) => 1 - (1 - t) ** 3;

/** The motion settings of a Harmoniser section, each a known word or false. */
export function harmoniserMotionOf(cfg = {}) {
  const on = (key) => cfg?.[key] === true;
  return {
    bloom: on('bloom'),
    arcs: on('arcs'),
    nameThrown: on('nameThrown'),
    intervals: on('intervals'),
    keyGlow: on('keyGlow'),
    releaseFade: on('releaseFade'),
    noteNames: on('noteNames'),
    demo: HARMONISER_DEMOS.includes(cfg?.demo) ? cfg.demo : 'off',
  };
}
export const HARMONISER_MOTION_SWITCHES = Object.freeze(['bloom', 'arcs', 'nameThrown', 'intervals', 'keyGlow', 'releaseFade', 'noteNames']);
/** Whether any of it is on: a harmoniser with none of it draws as it always has. */
export function harmoniserMoves(motion) {
  return motion.demo !== 'off' || HARMONISER_MOTION_SWITCHES.some((key) => motion[key]);
}

// --- The Demo -------------------------------------------------------------------------------------------

/** The note of scale degree `degree` (7 = the octave) of `scale` (semitones) from `tonic`. */
export function degreeNote(tonic, scale = [0, 2, 4, 5, 7, 9, 11], degree = 0) {
  const steps = Array.isArray(scale) && scale.length ? scale : [0, 2, 4, 5, 7, 9, 11];
  const d = Math.round(num(degree, 0));
  const octave = Math.floor(d / steps.length);
  return Math.round(num(tonic, 60)) + steps[((d % steps.length) + steps.length) % steps.length] + 12 * octave;
}
/**
 * The Melody demo `t` ms in, from `tonic` in `scale`: the note played (or null in a breath between notes),
 * which of the melody's notes, and how long it has sounded.
 */
export function melodyAt(t, tonic = 60, scale) {
  const ms = Math.max(0, num(t, 0));
  const slot = NOTE_MS + GAP_MS;
  const k = Math.floor(ms / slot);
  const into = ms - k * slot;
  const i = k % DEMO_MELODY.length;
  return { note: into < NOTE_MS ? degreeNote(tonic, scale, DEMO_MELODY[i]) : null, step: k, since: into };
}
/** The Scale demo `t` ms in: up the scale an octave a degree at a time, and back down. */
export function scaleAt(t, tonic = 60, scale) {
  const ms = Math.max(0, num(t, 0));
  const len = Array.isArray(scale) && scale.length ? scale.length : 7;
  const k = Math.floor(ms / DEGREE_MS);
  const lap = 2 * len;
  const at = k % lap;
  const degree = at <= len ? at : lap - at;
  return { note: degreeNote(tonic, scale, degree), step: k, degree, since: ms - k * DEGREE_MS };
}

/** Whether the Demo plays: not while a key is down, nor a while after the last was let go. */
export function demoPlays(now, releasedAt, held = false) {
  if (held) return false;
  return !(num(releasedAt, -1) >= 0 && num(now, 0) - releasedAt < DEMO_RESUME_MS);
}

// --- Chord ----------------------------------------------------------------------------------------------

/** How far into its bloom an added note is (0..1), `age` ms after the chord, `rank` notes out from the played one. */
export function bloomAt(age, rank = 1) {
  const a = num(age, -1) - Math.max(0, num(rank, 1) - 1) * BLOOM_STAGGER_MS;
  if (a < 0) return 0;
  return a >= BLOOM_MS ? 1 : easeOut(a / BLOOM_MS);
}
/** The interval from `played` to `note`, as a musician names it ("5", "b3", "9"). */
export function intervalName(played, note) {
  const d = Math.round(num(note, 0)) - Math.round(num(played, 0));
  const COMPOUND = { 12: '8', 13: 'b9', 14: '9', 15: '#9', 16: '10', 17: '11', 18: '#11', 19: '12', 20: 'b13', 21: '13', 22: 'b7', 23: '7' };
  const SIMPLE = ['1', 'b2', '2', 'b3', '3', '4', 'b5', '5', 'b6', '6', 'b7', '7'];
  if (d >= 12 && d < 24) return COMPOUND[d];
  if (d < 0) return `-${SIMPLE[(((-d) % 12) + 12) % 12]}`;
  return SIMPLE[d % 12];
}
/** A name thrown up: `{ dy, a }` `age` ms after, or null once gone. */
export function thrownAt(age, rise = 16) {
  const a = num(age, -1);
  if (a < 0 || a >= THROW_MS) return null;
  const p = a / THROW_MS;
  return { dy: -rise * easeOut(p), a: p < 0.5 ? 1 : 1 - (p - 0.5) / 0.5 };
}
/** An arc from `(x1, y)` to `(x2, y)` bowed up by `lift`, as an SVG path. */
export function arcPath(x1, x2, y, lift = 12) {
  const mx = (num(x1, 0) + num(x2, 0)) / 2;
  const h = Math.min(num(lift, 12), Math.abs(num(x2, 0) - num(x1, 0)) * 0.6 + 4);
  return `M ${num(x1, 0).toFixed(2)} ${num(y, 0).toFixed(2)} Q ${mx.toFixed(2)} ${(num(y, 0) - 2 * h).toFixed(2)} ${num(x2, 0).toFixed(2)} ${num(y, 0).toFixed(2)}`;
}

// --- Keys -----------------------------------------------------------------------------------------------

/** How much of a released key is left `age` ms after it was let go (0..1). */
export function releaseAt(age) {
  const a = num(age, -1);
  return a < 0 || a >= RELEASE_MS ? 0 : (1 - a / RELEASE_MS) ** 1.5;
}
