/**
 * Where the playing blocks are, frame by frame. HoSTage says it about ten times a second
 * (instrumentHostPlayhead); in between, the tempo carries it on.
 */
import { readable } from 'svelte/store';

const STILL = Object.freeze({ clips: {}, section: null });
const TRUST_MS = 500;      // no word for this long and it stands still
const wrap = (beats, length) => (length > 0 ? ((beats % length) + length) % length : beats);

let report = null;
let wake = () => {};

/** What a report says for a moment `now`, in ms. */
export function playheadAt(said, now) {
  if (!said) return STILL;
  const on = (Math.min(Math.max(0, now - said.at), TRUST_MS) * said.bpm) / 60000;
  const clips = {};
  for (const [id, clip] of Object.entries(said.clips)) clips[id] = wrap(clip.beats + on, clip.length);
  const { section } = said;
  if (!section) return { clips, section: null };
  const beats = section.length > 0 ? Math.min(section.length, section.beats + on) : 0;
  return { clips, section: { index: section.index, beats, progress: section.length > 0 ? beats / section.length : 0 } };
}

/** A message comes a little early or late; a small difference is eased in, or the line would shake. */
function eased(beats, before, length) {
  if (before === undefined) return beats;
  let off = beats - before;
  if (length > 0) off -= Math.round(off / length) * length;
  return Math.abs(off) < 0.15 ? before + off * 0.3 : beats;
}

export function readPlayhead(payload, previous, now) {
  const given = (payload?.clips ?? []).filter((clip) => clip?.clipId);
  if (!given.length && !payload?.section) return null;
  const before = playheadAt(previous, now).clips;
  return {
    at: now, bpm: Number(payload.bpm) || 0,
    clips: Object.fromEntries(given.map(({ clipId, beats, length }) => [clipId, { beats: eased(Number(beats) || 0, before[clipId], Number(length) || 0), length: Number(length) || 0 }])),
    section: payload.section ?? null,
  };
}

export function receivePlayhead(payload) {
  report = readPlayhead(payload, report, performance.now());
  wake();
}

/** { clips: { clipId: beats into the block }, section: { index, beats, progress } | null } */
export const hostPlayhead = readable(STILL, (set) => {
  let frame = 0;
  const step = () => {
    frame = 0;
    set(playheadAt(report, performance.now()));
    if (report) frame = requestAnimationFrame(step);
  };
  wake = () => { if (!frame) step(); };
  wake();
  return () => { wake = () => {}; cancelAnimationFrame(frame); };
});
