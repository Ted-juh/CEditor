/**
 * chordNames.js — a chord's name from its notes ("Cm7", "F/C"), and a note's ("C4"). Pure, and on its
 * own so a control that names what it plays (a Keyboard throwing its chord's name, the Keyboard
 * showcase) need not load the instrument host that chordBuilder.js, where these were written, uses.
 */
export const NOTE_NAMES = ['C', 'C♯', 'D', 'E♭', 'E', 'F', 'F♯', 'G', 'A♭', 'A', 'B♭', 'B'];
const pc = (n) => ((n % 12) + 12) % 12;
export const noteLabel = (n) => `${NOTE_NAMES[pc(n)]}${Math.floor(n / 12) - 1}`;

// Chord names by the interval set above the root, simplest first so a plain triad is never
// called something exotic.
const NAMED = [
  [[0, 4, 7], ''], [[0, 3, 7], 'm'], [[0, 7], '5'], [[0, 4, 7, 10], '7'],
  [[0, 4, 7, 11], 'maj7'], [[0, 3, 7, 10], 'm7'], [[0, 2, 7], 'sus2'], [[0, 5, 7], 'sus4'],
  [[0, 4, 7, 9], '6'], [[0, 3, 7, 9], 'm6'], [[0, 2, 4, 7], 'add9'], [[0, 2, 3, 7], 'madd9'],
  [[0, 2, 4, 7, 10], '9'], [[0, 2, 4, 7, 11], 'maj9'], [[0, 2, 3, 7, 10], 'm9'],
  [[0, 3, 6], 'dim'], [[0, 4, 8], 'aug'], [[0, 3, 6, 10], 'm7♭5'], [[0, 3, 6, 9], 'dim7'],
  [[0, 5, 7, 10], '7sus4'], [[0, 3, 7, 11], 'm(maj7)'],
];
export const sameSet = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);

/** What the notes are as a chord: its root and bass, 0 to 11, and what stands behind the root in its
    name; suffix null when it is no chord we know. */
export function findChord(notes) {
  const sorted = [...new Set((notes ?? []).map(Number))].sort((a, b) => a - b);
  if (sorted.length === 0) return null;
  const classes = [...new Set(sorted.map(pc))];
  const bass = pc(sorted[0]);
  if (classes.length === 1) return { root: bass, bass, suffix: '' };
  // The bass first: a chord is named from its lowest note when that works.
  for (const root of [bass, ...classes.filter((c) => c !== bass)]) {
    const intervals = [...new Set(classes.map((c) => pc(c - root)))].sort((a, b) => a - b);
    const hit = NAMED.find(([set]) => sameSet(set.map(pc).sort((a, b) => a - b), intervals));
    if (hit) return { root, bass, suffix: hit[1] };
  }
  return { root: bass, bass, suffix: null };
}

/** A name for any notes: "Cm7", "F/C", or the note names when it is not a chord we know. */
export function chordName(notes) {
  const sorted = [...new Set((notes ?? []).map(Number))].sort((a, b) => a - b);
  if (sorted.length === 0) return '—';
  const { root, bass, suffix } = findChord(sorted);
  if (suffix !== null) return `${NOTE_NAMES[root]}${suffix}${root === bass ? '' : `/${NOTE_NAMES[bass]}`}`;
  return sorted.map((n) => NOTE_NAMES[pc(n)]).join('·');
}
