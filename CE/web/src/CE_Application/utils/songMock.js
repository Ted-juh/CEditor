/** The browser preview's answer to the song commands; the host's own is handleSongCommands. */
import { blockAt, patternBeats } from './songGrid.js';

export const SONG_COMMANDS = ['addSongTrack', 'setSongTrack', 'removeSongTrack', 'moveSongTrack', 'addSongSection', 'setSongBlock', 'setSongBlocks', 'copySongBlocks', 'copySongSection'];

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

/** What was copied: whole, as the host keeps it. */
let copiedBlocks = [], copiedSection = null;

/** Edits `perf` in place. `normalize` is normalizePerformance, `mint` makes ids. */
export function songCommand(perf, payload, normalize, mint) {
  const { cmd } = payload;
  const song = perf.setlist.items.find((item) => item.itemId === payload.songId);
  if (!song) return;
  song.tracks ??= [];
  song.sections ??= [];
  const sceneBy = (sceneId) => perf.scenes.find((s) => s.sceneId === sceneId);
  const copyOf = (clip) => {
    const track = clip && perf.setlist.items.flatMap((item) => item.tracks ?? []).find((t) => t.trackId === clip.trackId);
    return track ? structuredClone({ track, clip, pattern: perf.patterns.find((p) => p.patternId === clip.patternId) }) : null;
  };
  const copyOfSection = (item) => structuredClone({ item, blocks: sceneBy(item.sceneId).clipIds.map((id) => copyOf(perf.clips.find((c) => c.clipId === id))).filter(Boolean) });
  const addCopy = (block, track, scene) => {
    const given = `${track.name} ${scene.name}`, pattern = structuredClone(block.pattern);
    Object.assign(pattern, { patternId: mint('mock-pattern'), name: given });
    for (const lane of pattern.lanes) Object.assign(lane, { laneId: mint('mock-lane'), targetPartId: track.partId });
    const clip = { ...structuredClone(block.clip), clipId: mint('mock-clip'), trackId: track.trackId, patternId: pattern.patternId,
      name: block.clip.name === block.pattern.name ? given : block.clip.name };
    perf.patterns.push(pattern);
    perf.clips.push(clip);
    scene.clipIds.push(clip.clipId);
  };
  if (cmd === 'copySongBlocks') { copiedBlocks = payload.blocks.map((b) => copyOf(blockAt(perf, b.sceneId, b.trackId))); return; }
  if (cmd === 'copySongSection') { copiedSection = copyOfSection(song.sections.find((s) => s.itemId === payload.itemId)); return; }
  if (cmd === 'setSongBlocks') {
    const puts = (payload.blocks ?? []).map((b) => {
      const block = b.clipId ? copyOf(perf.clips.find((c) => c.clipId === b.clipId)) : copiedBlocks[b.copied];
      const track = song.tracks.find((t) => t.trackId === b.trackId);
      return { block, track, scene: sceneBy(b.sceneId), same: !!b.same && block?.track.trackId === track?.trackId && perf.clips.some((c) => c.clipId === block.clip.clipId) };
    });
    if (puts.some((p) => !p.block || !p.track || !p.scene || p.block.track.kind !== p.track.kind)) return;
    for (const place of [...(payload.remove ?? []), ...payload.blocks ?? []]) {
      const scene = sceneBy(place.sceneId), there = blockAt(perf, place.sceneId, place.trackId);
      if (there) scene.clipIds = scene.clipIds.filter((id) => id !== there.clipId);
    }
    for (const { block, track, scene, same } of puts) if (same) scene.clipIds.push(block.clip.clipId); else addCopy(block, track, scene);
    dropUnusedSongScenes(perf);
    return;
  }
  if (cmd === 'addSongSection') {
    if (perf.arrangement.playing && perf.arrangement.songId === song.itemId) return;
    const from = song.sections.find((s) => s.itemId === payload.fromItemId);
    const source = from ? copyOfSection(from) : payload.copied ? copiedSection : null;
    const scene = normalize({ scenes: [{ sceneId: mint('mock-scene'), songId: song.itemId,
      name: payload.name || `Section ${song.sections.length + 1}`, clipIds: [] }] }).scenes[0];
    perf.scenes.push(scene);
    for (const block of source?.blocks ?? []) {
      const track = song.tracks.find((t) => t.trackId === block.track.trackId) ?? song.tracks.find((t) => t.kind === block.track.kind && t.name === block.track.name);
      if (track) addCopy(block, track, scene);
    }
    song.sections.splice(payload.index ?? song.sections.length, 0, { chart: '', commandSteps: [], ...structuredClone(source?.item ?? {}),
      itemId: mint('mock-arrangement'), name: scene.name, sceneId: scene.sceneId, sceneName: scene.name, missing: false, bars: Number(payload.bars ?? source?.item.bars ?? 8) });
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
    } else if (payload.action === 'put') {
      if (perf.clips.some((c) => c.clipId === payload.clipId)) replace(scene, present?.clipId, payload.clipId);
    } else if (payload.action === 'remove') replace(scene, present?.clipId, '');
  }
  dropUnusedSongScenes(perf);
}
