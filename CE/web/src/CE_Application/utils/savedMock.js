/** The browser preview's answer to saving a song, a pattern or a modulator on its own; the host's is HostService_10.cpp. */
export const SAVED_COMMANDS = ['saveAs', 'openSaved', 'deleteSaved', 'refreshSaved'];

const files = new Map();   // "kind/name" -> what was saved
const copy = (value) => JSON.parse(JSON.stringify(value));

const find = {
  song(state, id) {
    const perf = state.performance;
    const song = perf.setlist.items.find((item) => item.itemId === id);
    if (!song) return null;
    const scenes = perf.scenes.filter((s) => s.sceneId === song.sceneId || song.sections.some((item) => item.sceneId === s.sceneId));
    const clips = perf.clips.filter((c) => scenes.some((s) => s.clipIds.includes(c.clipId)));
    return { song, scenes, clips, patterns: perf.patterns.filter((p) => clips.some((c) => c.patternId === p.patternId)) };
  },
};
const pattern = (state, id) => state.performance.patterns.find((p) => p.patternId === id);
const BLOCKS = ['notes', 'drums', 'chords'];
for (const kind of ['pattern', ...BLOCKS]) find[kind] = pattern;
const call = {
  song: (state, id, name) => { for (const item of state.performance.setlist.items) if (item.itemId === id) item.name = name; },
};
const open = {
  song(state, saved, mint) {
    let text = JSON.stringify(saved);
    const ids = [saved.song.itemId, ...saved.song.sections.map((s) => s.itemId), ...saved.song.tracks.map((t) => t.trackId),
      ...saved.scenes.map((s) => s.sceneId), ...saved.clips.map((c) => c.clipId), ...saved.patterns.flatMap((p) => [p.patternId, ...p.lanes.map((l) => l.laneId)])];
    for (const id of new Set(ids.filter(Boolean))) text = text.replaceAll(`"${id}"`, `"${mint('mock-saved')}"`);
    const made = JSON.parse(text), perf = state.performance;
    perf.setlist.items.push(made.song);
    perf.scenes.push(...made.scenes);
    perf.clips.push(...made.clips);
    perf.patterns.push(...made.patterns);
    return made.song.itemId;
  },
};

const callPattern = (state, id, name) => {
  pattern(state, id).name = name;
  for (const clip of state.performance.clips) if (clip.patternId === id && clip.trackId) clip.name = name;
};
const openPattern = (state, saved, mint, { id, trackId, sceneId }) => {
  const perf = state.performance, there = trackId && pattern(state, id);
  const track = perf.setlist.items.flatMap((song) => song.tracks ?? []).find((t) => t.trackId === trackId);
  for (const lane of saved.lanes) Object.assign(lane, { laneId: mint('mock-lane') }, track ? { targetPartId: track.partId } : {});
  saved.patternId = there ? id : mint('mock-pattern');
  if (there) { Object.assign(there, saved); return id; }
  perf.patterns.push(saved);
  if (track) {
    const clipId = mint('mock-clip');
    perf.clips.push({ clipId, trackId, patternId: saved.patternId, name: saved.name, loop: true });
    perf.scenes.find((s) => s.sceneId === sceneId).clipIds.push(clipId);
  }
  return saved.patternId;
};
for (const kind of ['pattern', ...BLOCKS]) { call[kind] = callPattern; open[kind] = openPattern; }

const MODULATORS = { lfo: ['midiLfos', 'lfoId'], envelope: ['envelopes', 'envelopeId'], mseg: ['msegs', 'msegId'], random: ['randomModulators', 'randomId'] };
for (const [kind, [list, key]] of Object.entries(MODULATORS)) {
  find[kind] = (state, id) => state.rack[list].find((one) => one[key] === id);
  call[kind] = (state, id, name) => { find[kind](state, id).name = name; };
  open[kind] = (state, { outputs, enabled, ...saved }, mint, { id }) => {
    const here = find[kind](state, id);
    if (here) Object.assign(here, saved, { [key]: id });
    return here && id;
  };
}

/** Edits `state` in place and returns its new `saved`. */
export function savedCommand(state, payload, mint) {
  const { cmd, kind } = payload;
  const marks = copy(state.saved.marks);
  const name = String(payload.name ?? '').trim() || marks[payload.id]?.name;
  const key = `${kind}/${name}`;
  if (cmd === 'saveAs' && name) {
    if (payload.name) call[kind](state, payload.id, name);
    const made = find[kind]?.(state, payload.id);
    if (made) { files.set(key, copy(made)); marks[payload.id] = { kind, name, changed: false }; }
  } else if (cmd === 'deleteSaved') {
    files.delete(key);
    for (const [id, as] of Object.entries(marks)) if (as.kind === kind && as.name === name) delete marks[id];
  } else if (cmd === 'openSaved' && files.has(key)) {
    const id = open[kind](state, copy(files.get(key)), mint, payload);
    if (id) { marks[id] = { kind, name, changed: false }; call[kind](state, id, name); }
  }
  for (const [id, as] of Object.entries(marks)) {
    const now = find[as.kind]?.(state, id);
    if (!now) delete marks[id];
  }
  const lists = {};
  for (const at of files.keys()) { const [k, ...rest] = at.split('/'); (lists[k] ??= []).push({ name: rest.join('/'), savedAtMs: 0 }); }
  return { lists, marks };
}
