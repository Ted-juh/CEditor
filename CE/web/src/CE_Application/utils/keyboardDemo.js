/**
 * keyboardDemo.js — what a keyboard's Demo plays: a phrase, or chords, on its own keys, so it moves
 * in Preview with nothing plugged in (the Keyboard showcase, phase 2: docs/design/component-presets.md,
 * The Keyboard).
 *
 * It lights keys and sends nothing, and the preview surface runs it only in Preview, never in an
 * exported plug-in, as a meter's test signal. Both are written here, not borrowed from a song: an
 * arpeggio up and down the keyboard's own key, and the I-V-vi-IV round every pop record shares.
 *
 * PURE: what is held `t` ms into the loop, for a keyboard's range and key.
 */
import { isInScale, normalizeContext } from './musicalContext.js';

export const DEMO_KINDS = Object.freeze(['off', 'phrase', 'chords']);

const PHRASE_STEP_MS = 260;
const PHRASE_GATE_MS = 210;
// Scale degrees, 0 the tonic, as steps of the key's own scale; a velocity each, so a light that
// follows velocity has something to show.
// Within an octave of the tonic, so it fits the default two octaves wherever the tonic falls.
const PHRASE = [[0, 100], [2, 64], [4, 84], [7, 118], [6, 72], [4, 96], [2, 58], [1, 80], [0, 92], [4, 66], [2, 74], [0, 110]];
const PHRASE_REST_MS = 520;

const CHORD_STEP_MS = 900;
const CHORD_GATE_MS = 760;
// I, V, vi, IV, as scale degrees of their roots; each a triad stacked in thirds of the scale.
const CHORDS = [[0, 96], [4, 84], [5, 76], [3, 88]];

/** How long one pass of a demo lasts, in ms. */
export function demoLength(kind) {
  if (kind === 'phrase') return PHRASE.length * PHRASE_STEP_MS + PHRASE_REST_MS;
  if (kind === 'chords') return CHORDS.length * CHORD_STEP_MS;
  return 0;
}

/** The key's scale as semitones above its tonic, from whatever the keyboard's context says. */
function scaleSteps(context) {
  const key = normalizeContext(context ?? { root: 0, scale: 'major' });
  const steps = [];
  for (let s = 0; s < 12; s += 1) if (isInScale(key.root + s, key)) steps.push(s);
  return { root: key.root, steps: steps.length >= 5 ? steps : [0, 2, 4, 5, 7, 9, 11] };
}

/** The note `degree` steps of the scale above (or below) `tonic`. */
function degreeNote(tonic, steps, degree) {
  const n = steps.length;
  const octave = Math.floor(degree / n);
  const index = ((degree % n) + n) % n;
  return tonic + octave * 12 + steps[index];
}

/** The tonic the demo plays from: the key's tonic nearest a fifth below the middle of the range; null where none is on the keys. */
function demoTonic(lowNote, highNote, root) {
  const target = Math.round((lowNote + highNote) / 2) - 7;
  let best = null;
  for (let n = lowNote; n <= highNote; n += 1) {
    if (((n - root) % 12 + 12) % 12 !== 0) continue;
    if (best === null || Math.abs(n - target) < Math.abs(best - target)) best = n;
  }
  return best;
}

/**
 * What the demo holds `t` ms into its loop: `[{ note, velocity }]`, inside the keyboard's range
 * (a note that would fall off either end is left out, not moved: a demo that plays wrong notes to
 * stay on the keys is worse than one that rests).
 */
export function demoHeld(kind, t, { lowNote = 48, highNote = 72, context = null } = {}) {
  const length = demoLength(kind);
  if (!length) return [];
  const at = ((Number(t) % length) + length) % length;
  const { root, steps } = scaleSteps(context);
  const tonic = demoTonic(lowNote, highNote, root);
  if (tonic === null) return [];
  const inRange = (entry) => entry.note >= lowNote && entry.note <= highNote;
  if (kind === 'phrase') {
    const step = Math.floor(at / PHRASE_STEP_MS);
    if (step >= PHRASE.length || at - step * PHRASE_STEP_MS >= PHRASE_GATE_MS) return [];
    const [degree, velocity] = PHRASE[step];
    return [{ note: degreeNote(tonic, steps, degree), velocity }].filter(inRange);
  }
  const step = Math.floor(at / CHORD_STEP_MS);
  if (at - step * CHORD_STEP_MS >= CHORD_GATE_MS) return [];
  const [degree, velocity] = CHORDS[step];
  return [0, 2, 4].map((third) => ({ note: degreeNote(tonic, steps, degree + third), velocity })).filter(inRange);
}
