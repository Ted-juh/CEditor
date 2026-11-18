import { stageCommandAllowed } from './stageLock.js';

export function paletteResults(query, state, records, recent = []) {
  const term = query.trim().toLowerCase();
  const partId = state.rack.focusedPartId;
  const rows = [];
  function add(command, label, hint, args = [], aliases = '', id = command) {
    if (!stageCommandAllowed(state.stageLocked, command)) return;
    const words = (label + ' ' + aliases).toLowerCase();
    if (term && !term.split(/\s+/).every(word => words.includes(word))) return;
    rows.push({ id, command, label, hint, args });
  }
  if (state.editHistory.canUndo) add('undoHostEdit', 'Undo ' + state.editHistory.undoLabel, 'Ctrl+Z');
  if (state.editHistory.canRedo) add('redoHostEdit', 'Redo ' + state.editHistory.redoLabel, 'Ctrl+Shift+Z');
  add('panic', 'Panic', 'Release all sounding notes', [], 'stuck notes');
  add('transportPlay', 'Play transport', 'Transport');
  add('transportStop', 'Stop transport', 'Transport');
  add('addPart', 'Add empty part', 'Rack');
  const recentValue = prefix => recent.find(id => typeof id === 'string' && id.startsWith(prefix + '/'))?.split('/')[1];
  const tempoQuery = term || 'tempo ' + (recentValue('tempo') ?? '');
  const tempo = /^(?:tempo|bpm)\s+(\d+(?:\.\d+)?)$/.exec(tempoQuery);
  if (tempo && +tempo[1] >= 20 && +tempo[1] <= 300)
    add('setTempo', 'Tempo ' + tempo[1] + ' BPM', 'Transport', [+tempo[1]], '', 'tempo/' + tempo[1]);
  const transposeQuery = term || 'transpose ' + (recentValue('transpose') ?? '');
  const transpose = /^transpose\s+([+-]?\d+)$/.exec(transposeQuery);
  if (partId && transpose && Math.abs(+transpose[1]) <= 60)
    add('setPartMidiRules', 'Transpose ' + transpose[1], 'Part MIDI rules · semitones', [partId, { transpose: +transpose[1] }], '', 'transpose/' + transpose[1]);
  for (const [i, part] of state.rack.parts.entries()) {
    const label = part.name || part.pluginName || 'Empty';
    add('focusPart', 'Select part ' + (i + 1) + ' · ' + label, 'Rack', [part.partId], part.presetName || '', 'part/' + part.partId);
  }
  for (const instrument of state.instruments)
    add('loadInstrument', 'Load ' + instrument.name, 'Plug-in · ' + instrument.vendor, [partId, instrument.ceId], '', 'plugin/' + instrument.ceId);
  for (const record of records) {
    if (record.type === 'preset' && record.available && !record.isEffect)
      add('loadLibraryRecord', 'Load ' + record.name, 'Sounds · ' + record.targetCeId, [record.recordId, 'focused', partId], '', 'sound/' + record.recordId);
  }
  for (const [index, song] of state.performance.setlist.items.entries())
    add('setlistGo', 'Go to ' + song.name, 'Setlist', [index], 'song', 'song/' + song.itemId);
  if (!term && recent.length) {
    const rank = new Map(recent.map((id, i) => [id, i]));
    rows.sort((a, b) => (rank.get(a.id) ?? Infinity) - (rank.get(b.id) ?? Infinity));
  }
  return rows;
}
