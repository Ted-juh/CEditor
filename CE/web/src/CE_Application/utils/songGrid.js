/**
 * A song read as a grid: its tracks are rows, its sections columns, and a block is the clip where
 * they cross. The same block can stand in several sections; it is then one block, changed once.
 */
import { notesOf } from './noteGrid.js';
import { findChord } from './chordNames.js';

export const SECTION_NAMES = ['Intro', 'Verse', 'Pre-chorus', 'Chorus', 'Bridge', 'Break', 'Solo', 'Outro'];
export const TRACK_KINDS = [{ value: 'notes', label: 'Notes' }, { value: 'chords', label: 'Chords' }, { value: 'drums', label: 'Drums' }];

export const sceneOf = (performance, section) => performance.scenes.find((s) => s.sceneId === section?.sceneId) ?? null;
export const patternOf = (performance, clip) => performance.patterns.find((p) => p.patternId === clip?.patternId) ?? null;

export function blockAt(performance, sceneId, trackId) {
  const scene = performance.scenes.find((s) => s.sceneId === sceneId);
  return performance.clips.find((clip) => clip.trackId === trackId && scene?.clipIds.includes(clip.clipId)) ?? null;
}

/** Each section once, in the order it first plays: "Verse" twice in a song is one section. */
export function distinctSections(song) {
  const seen = new Set();
  return (song?.sections ?? []).filter((s) => !seen.has(s.sceneId) && seen.add(s.sceneId));
}

/** The blocks a track has in this song, each once. */
export function trackBlocks(performance, song, trackId) {
  const found = distinctSections(song).map((s) => blockAt(performance, s.sceneId, trackId)).filter(Boolean);
  return found.filter((clip, i) => found.indexOf(clip) === i);
}

/** The places in the song where a block plays, counting a repeated section each time. */
export const usesOf = (performance, song, clip) => (song?.sections ?? [])
  .filter((s) => sceneOf(performance, s)?.clipIds.includes(clip.clipId)).length;

/** `cells` ([{ trackId, sceneId }]) so many tracks down and sections on; null when one would stand
    nowhere or on a track of another kind. */
export function shiftCells(song, cells, down, on) {
  const sections = distinctSections(song);
  const moved = cells.map((cell) => {
    const row = song.tracks.findIndex((t) => t.trackId === cell.trackId), track = song.tracks[row + down];
    const section = sections[sections.findIndex((s) => s.sceneId === cell.sceneId) + on];
    return track && section && track.kind === song.tracks[row].kind ? { trackId: track.trackId, sceneId: section.sceneId } : null;
  });
  return moved.every(Boolean) ? moved : null;
}

const sameCell = (a, b) => a.trackId === b.trackId && a.sceneId === b.sceneId;

/** The edit that moves blocks there, for setSongBlocks. What stood there goes where they came from,
    so nothing is lost by dropping. */
export function moveEdit(performance, song, cells, down, on) {
  const to = shiftCells(song, cells, down, on);
  if (!to) return null;
  const clipAt = (cell) => blockAt(performance, cell.sceneId, cell.trackId)?.clipId;
  const put = (clipId, from, cell) => ({ ...cell, clipId, same: from.trackId === cell.trackId });
  const blocks = cells.map((cell, i) => put(clipAt(cell), cell, to[i]));
  to.forEach((cell) => {
    if (!clipAt(cell) || cells.some((c) => sameCell(c, cell))) return;
    let back = cell;
    for (let i = to.findIndex((c) => sameCell(c, back)); i >= 0; i = to.findIndex((c) => sameCell(c, back))) back = cells[i];
    blocks.push(put(clipAt(cell), cell, back));
  });
  return { blocks, remove: cells.filter((cell) => !blocks.some((b) => sameCell(b, cell))) };
}

/** A name nobody in the song has yet: Verse, Verse 2, Verse 3. */
export function freshName(name, taken) {
  if (!taken.includes(name)) return name;
  const base = name.replace(/ \d+$/, '');
  let n = 2;
  while (taken.includes(`${base} ${n}`)) n += 1;
  return `${base} ${n}`;
}

export const patternBeats = (pattern) => Math.max(0.25, ...(pattern?.lanes ?? []).map((lane) => lane.stepCount / Math.max(1, lane.stepsPerBeat)));

/** What a block looks like, small: rectangles in beats across and 0..1 down. */
export function blockPicture(pattern) {
  const lanes = pattern?.lanes ?? [];
  const drums = lanes.filter((lane) => lane.type === 'drum' && lane.steps.some((s) => s.active));
  if (drums.length) return drums.flatMap((lane, row) => lane.steps.flatMap((step, i) => (step.active
    ? [{ x: i / lane.stepsPerBeat, w: 0.7 / lane.stepsPerBeat, y: row / drums.length, h: 0.7 / drums.length }] : [])));
  const lane = lanes.find((l) => l.type === 'note' || l.type === 'chord');
  if (!lane) return [];
  const notes = notesOf(lane.steps, lane.type === 'chord');
  const all = notes.flatMap((n) => n.pitches);
  if (!all.length) return [];
  const low = Math.min(...all), span = Math.max(6, Math.max(...all) - low);
  return notes.flatMap((n) => n.pitches.map((pitch) => ({ x: n.index / lane.stepsPerBeat, w: Math.max(0.15, (n.length - 0.12) / lane.stepsPerBeat),
    y: 0.84 * (1 - (pitch - low) / span), h: 0.16 })));
}

/** How far through a lane its block is, 0..1, from hostPlayhead; null while it does not play. */
export function playingAt(clip, lane, playhead) {
  const gone = clip && playhead.clips[clip.clipId];
  if (gone === undefined || gone === null || !lane?.stepCount) return null;
  const beats = lane.stepCount / Math.max(1, lane.stepsPerBeat);
  return (gone % beats) / beats;
}

/** The step a lane is at; -1 while it does not play. */
export function playingStep(clip, lane, playhead) {
  const at = playingAt(clip, lane, playhead);
  return at === null ? -1 : Math.min(lane.stepCount - 1, Math.floor(at * lane.stepCount));
}

/** The track the others follow: the song's first chords track. */
export const leadTrack = (song) => song?.tracks.find((t) => t.kind === 'chords') ?? null;

/** The chords of a section, as sets of notes, in the order they are written. */
export function sectionChords(performance, song, sceneId) {
  const lead = leadTrack(song);
  const pattern = lead && patternOf(performance, blockAt(performance, sceneId, lead.trackId));
  const lane = pattern?.lanes.find((l) => l.type === 'chord');
  return lane ? notesOf(lane.steps, true).map((n) => n.pitches) : [];
}

/** followedNote in PatternCompiler.cpp: a written note as it sounds over a chord. */
export function followedNote(note, follow, chord) {
  if (!chord?.length || (follow !== 'nearest' && follow !== 'root')) return note;
  const classes = new Set(chord.map((n) => n % 12));
  const has = (n) => classes.has(((n % 12) + 12) % 12);
  if (follow === 'nearest') {
    for (let away = 0; away <= 6; away += 1) {
      if (note - away >= 0 && has(note - away)) return note - away;
      if (note + away <= 127 && has(note + away)) return note + away;
    }
    return note;
  }
  const { root } = findChord(chord);
  const degree = note % 12;
  const choices = { 3: [3, 4, 5, 2], 4: [4, 3, 5, 2], 7: [7, 6, 8], 10: [10, 11, 9], 11: [11, 10, 9] }[degree] ?? [];
  const plays = choices.find((c) => has(root + c)) ?? degree;
  return Math.max(0, Math.min(127, note - degree + (root > 6 ? root - 12 : root) + plays));
}
