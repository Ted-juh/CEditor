/** The browser preview's answer to the song commands; the host's own is handleSongCommands. */
import { blockAt, patternBeats } from './songGrid.js';

export const SONG_COMMANDS = ['addSongTrack', 'setSongTrack', 'removeSongTrack', 'moveSongTrack', 'addSongSection', 'setSongBlock'];

export function dropUnusedSongScenes(perf) {
  const used = new Set(perf.setlist.items.flatMap((song) => [song.sceneId, ...(song.sections ?? []).map((s) => s.sceneId)]));
  const tracks = new Set(perf.setlist.items.flatMap((song) => (song.tracks ?? []).map((t) => t.trackId)));
  perf.scenes = perf.scenes.filter((s) => !s.songId || used.has(s.sceneId));
  const gone = perf.clips.filter((c) => c.trackId && (!tracks.has(c.trackId) || !perf.scenes.some((s) => s.clipIds.includes(c.clipId))));
  perf.clips = perf.clips.filter((c) => !gone.includes(c));
  perf.patterns = perf.patterns.filter((p) => !gone.some((c) => c.patternId === p.patternId) || perf.clips.some((c) => c.patternId === p.patternId));
}

/** Where the preview's blocks are; `elapsed` is how long since the last look, in seconds. */
let gone = 0;
let placed = null;
export function songPlayhead(perf, elapsed) {
  const { transport, arrangement } = perf;
  if (!transport.playing) { gone = 0; return null; }
  const bpm = transport.tempo || 120;
  const beatsPerBar = transport.numerator * 4 / transport.denominator || 4;
  if (arrangement.placed && arrangement.placed !== placed) { placed = arrangement.placed; gone = placed.into * beatsPerBar; }
  else gone += (elapsed * bpm) / 60;
  const item = arrangement.playing ? arrangement.items[arrangement.currentIndex] : null;
  const length = (item?.bars ?? 1) * beatsPerBar;
  const beat = Math.floor(gone);
  return { bpm, bar: Math.floor(beat / beatsPerBar) + 1, beat: (beat % beatsPerBar) + 1, clips: perf.clips.filter((clip) => clip.active).map((clip) => {
    const beats = patternBeats(perf.patterns.find((p) => p.patternId === clip.patternId));
    return { clipId: clip.clipId, beats: gone % beats, length: beats };
  }), ...(item ? { section: { index: arrangement.currentIndex, beats: gone % length, length } } : {}) };
}

/** Edits `perf` in place. `normalize` is normalizePerformance, `mint` makes ids. */
export function songCommand(perf, payload, normalize, mint) {
  const { cmd } = payload;
  const song = perf.setlist.items.find((item) => item.itemId === payload.songId);
  if (!song) return;
  song.tracks ??= [];
  song.sections ??= [];
  if (cmd === 'addSongSection') {
    if (perf.arrangement.playing && perf.arrangement.songId === song.itemId) return;
    const from = perf.scenes.find((s) => s.sceneId === payload.fromSceneId);
    const scene = normalize({ scenes: [{ sceneId: mint('mock-scene'), songId: song.itemId,
      name: payload.name || `Section ${song.sections.length + 1}`, clipIds: [...(from?.clipIds ?? [])] }] }).scenes[0];
    perf.scenes.push(scene);
    song.sections.push({ itemId: mint('mock-arrangement'), name: scene.name, sceneId: scene.sceneId, sceneName: scene.name,
      missing: false, bars: Number(payload.bars ?? 8), chart: '', commandSteps: [] });
    return;
  }
  if (cmd === 'addSongTrack') {
    song.tracks.push({ trackId: mint('mock-track'), name: payload.name || `Track ${song.tracks.length + 1}`,
      partId: payload.partId ?? '', kind: payload.kind || 'notes', follow: 'off', silent: false });
    return;
  }
  const track = song.tracks.find((t) => t.trackId === payload.trackId);
  if (!track) return;
  if (cmd === 'setSongTrack') {
    if (payload.name) track.name = payload.name;
    if (payload.follow) track.follow = payload.follow;
    if (payload.silent !== undefined) track.silent = payload.silent;
    if (payload.byHand !== undefined) track.byHand = payload.byHand;
    if (payload.partId) {
      track.partId = payload.partId;
      for (const clip of perf.clips.filter((c) => c.trackId === track.trackId))
        for (const lane of perf.patterns.find((p) => p.patternId === clip.patternId)?.lanes ?? []) lane.targetPartId = track.partId;
    }
  } else if (cmd === 'removeSongTrack') {
    song.tracks = song.tracks.filter((t) => t !== track);
  } else if (cmd === 'moveSongTrack') {
    song.tracks = song.tracks.filter((t) => t !== track);
    song.tracks.splice(payload.index, 0, track);
  } else {
    const scene = perf.scenes.find((s) => s.sceneId === payload.sceneId);
    if (!scene) return;
    const present = blockAt(perf, scene.sceneId, track.trackId);
    const replace = (where, old, clipId) => {
      where.clipIds = where.clipIds.filter((id) => id !== old);
      if (clipId && !where.clipIds.includes(clipId)) where.clipIds.push(clipId);
    };
    const beatsPerBar = perf.transport.numerator * 4 / perf.transport.denominator || 4;
    const add = (pattern) => {
      const clipId = mint('mock-clip');
      perf.patterns.push(pattern);
      perf.clips.push(normalize({ clips: [{ clipId, trackId: track.trackId, name: pattern.name, patternId: pattern.patternId }] }).clips[0]);
      replace(scene, present?.clipId, clipId);
    };
    const pattern = present && perf.patterns.find((p) => p.patternId === present.patternId);
    if (payload.action === 'new') {
      const beats = Number(payload.bars ?? 1) * beatsPerBar;
      let rate = track.kind === 'chords' ? 1 : 4;
      while (rate > 1 && beats * rate > 64) rate /= 2;
      const patternId = mint('mock-pattern');
      const lane = { targetPartId: track.partId, resolved: true, stepsPerBeat: rate, stepCount: Math.min(64, beats * rate),
        steps: Array.from({ length: Math.min(64, beats * rate) }, () => ({})) };
      add(normalize({ patterns: [{ patternId, name: `${track.name} ${scene.name}`, lanes: track.kind === 'drums'
        ? [[36, 'Kick'], [38, 'Snare'], [42, 'Closed hat'], [46, 'Open hat'], [39, 'Clap'], [45, 'Tom'], [49, 'Crash'], [51, 'Ride']]
          .map(([drumNote, name]) => ({ ...lane, laneId: mint('mock-lane'), type: 'drum', drumNote, name, channel: 10 }))
        : [{ ...lane, laneId: mint('mock-lane'), type: track.kind === 'chords' ? 'chord' : 'note', name: track.name }] }] }).patterns[0]);
    } else if (payload.action === 'own' && pattern) {
      const own = structuredClone(pattern);
      own.patternId = mint('mock-pattern');
      own.name = `${track.name} ${scene.name}`;
      for (const lane of own.lanes) lane.laneId = mint('mock-lane');
      add(own);
    } else if (payload.action === 'length' && pattern) {
      const beats = Number(payload.bars) * beatsPerBar;
      for (const lane of pattern.lanes) {
        while (lane.stepsPerBeat % 2 === 0 && beats * lane.stepsPerBeat > 64) {
          lane.stepsPerBeat /= 2;
          lane.steps = lane.steps.filter((_, i) => i % 2 === 0);
        }
        const old = lane.steps;
        lane.stepCount = Math.min(64, beats * lane.stepsPerBeat);
        lane.steps = Array.from({ length: lane.stepCount }, (_, i) => structuredClone(old[i % old.length]));
      }
    } else if (payload.action === 'put' || payload.action === 'move') {
      const from = perf.scenes.find((s) => s.sceneId === payload.fromSceneId);
      const clipId = from ? blockAt(perf, from.sceneId, track.trackId)?.clipId : payload.clipId;
      if (clipId && from !== scene) {
        if (payload.action === 'move' && from) replace(from, clipId, present?.clipId);
        replace(scene, present?.clipId, clipId);
      }
    } else if (payload.action === 'remove') replace(scene, present?.clipId, '');
  }
  dropUnusedSongScenes(perf);
}
