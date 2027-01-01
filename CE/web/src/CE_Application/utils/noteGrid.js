/**
 * Editing a lane's steps as notes: a note is an active step, as long as its gate and the tied
 * steps after it. Every edit works on a copy of the steps and answers with the steps it changed,
 * so moving a note, which touches several, goes out as one edit.
 */
const MAX_GATE = 4;                 // the longest a step's own gate can be; past it, ties
export const FIELDS = ['active', 'note', 'velocity', 'gate', 'microtiming', 'probability', 'ratchets',
  'accent', 'slide', 'tie', 'every', 'offset'];

export const starts = (step) => !!step?.active && !step.tie;
export const pitchesOf = (step, chord) => (chord && step.chordNotes?.length ? step.chordNotes : [step.note]);

const tiesAfter = (steps, index) => {
  let n = 0;
  while (steps[index + 1 + n]?.tie) n += 1;
  return n;
};
export const lengthOf = (steps, index) => (steps[index].gate ?? 0.5) + tiesAfter(steps, index);

/** Every note to draw: where it starts, how long it is and at which pitches. */
export const notesOf = (steps, chord) => steps.flatMap((step, index) => (starts(step)
  ? [{ index, length: Math.min(lengthOf(steps, index), steps.length - index), pitches: pitchesOf(step, chord), step }] : []));

/** How many steps a note at `index` has before the next one, or the end. */
export function roomAt(steps, index) {
  let next = index + 1;
  while (next < steps.length && !starts(steps[next])) next += 1;
  return next - index;
}

export const copySteps = (steps) => steps.map((step) => ({ ...step, chordNotes: [...(step.chordNotes ?? [])] }));

function release(steps, index) {
  for (let n = tiesAfter(steps, index); n > 0; n -= 1) Object.assign(steps[index + n], { tie: false, active: false });
}

export function setLength(steps, index, length) {
  const wanted = Math.max(0.1, Math.min(length, roomAt(steps, index)));
  release(steps, index);
  const ties = Math.max(0, Math.ceil(wanted - MAX_GATE - 1e-6));
  steps[index].gate = wanted - ties;
  for (let n = 1; n <= ties; n += 1) Object.assign(steps[index + n], { tie: true, active: false });
}

export function removeNote(steps, index) {
  release(steps, index);
  steps[index].active = false;
}

/** The note that is still sounding at `index`, having started before it; -1 for none. */
export function coveredBy(steps, index) {
  for (let i = index - 1; i >= 0; i -= 1)
    if (starts(steps[i])) return i + lengthOf(steps, i) > index + 0.05 ? i : -1;
  return -1;
}

/** Puts a note at `index`, over what was there; one still sounding ends where it starts. */
export function placeNote(steps, index, pitches, length, from = null) {
  const before = coveredBy(steps, index);
  if (starts(steps[index])) release(steps, index);
  Object.assign(steps[index], { active: false, tie: false });
  if (before >= 0) {
    release(steps, before);
    steps[before].gate = Math.min(MAX_GATE, index - before);
    for (let n = 1; n <= index - before - MAX_GATE; n += 1) Object.assign(steps[before + n], { tie: true, active: false });
  }
  if (from) for (const field of FIELDS) if (from[field] !== undefined) steps[index][field] = from[field];
  Object.assign(steps[index], { active: true, tie: false, note: pitches[0], chordNotes: [...pitches].sort((a, b) => a - b) });
  setLength(steps, index, length);
}

/** The steps without the notes in `remove` and with those in `put`, each { index, pitch, length, step }. */
export function withNotes(steps, chord, remove, put) {
  const next = copySteps(steps);
  for (const index of new Set(remove.map((n) => n.index))) {
    const gone = remove.filter((n) => n.index === index).map((n) => n.pitch);
    const left = chord ? pitchesOf(steps[index], true).filter((p) => !gone.includes(p)) : [];
    if (left.length) Object.assign(next[index], { note: left[0], chordNotes: left });
    else removeNote(next, index);
  }
  for (const index of [...new Set(put.map((n) => n.index))].sort((a, b) => a - b)) {
    const notes = put.filter((n) => n.index === index);
    const there = chord && starts(next[index]) ? pitchesOf(next[index], true) : [];
    placeNote(next, index, chord ? [...new Set([...there, ...notes.map((n) => n.pitch)])].slice(0, 16) : [notes[0].pitch],
      Math.max(...notes.map((n) => n.length)), notes[0].step);
  }
  return next;
}

const differs = (a, b) => (typeof a === 'number' && typeof b === 'number' ? Math.abs(a - b) > 1e-4 : a !== b);

/** The steps `after` has changed from `before`, as setSteps wants them. */
export function changedSteps(before, after, chord) {
  const edits = [];
  after.forEach((step, index) => {
    const edit = {};
    for (const field of FIELDS)
      if (step[field] !== undefined && differs(step[field], before[index]?.[field])) edit[field] = step[field];
    if (chord && String(step.chordNotes) !== String(before[index]?.chordNotes ?? [])) edit.chord = step.chordNotes;
    if (Object.keys(edit).length) edits.push({ index, ...edit });
  });
  return edits;
}
