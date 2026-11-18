import { writable } from 'svelte/store';

export const modulationDrag = writable(null);
export const modulationLabels = {
  modWheel: 'MW', velocity: 'VEL', channelPressure: 'AT', expression: 'EXP',
  macro: 'MAC', lfo: 'LFO', envelope: 'ENV', mseg: 'MSEG', random: 'RND',
  polyAftertouch: 'PAT', pitchBend: 'PB', midiCc: 'CC',
};

export function modulationSources(rack) {
  const sources = [
    ['modWheel', 'Mod wheel'], ['velocity', 'Velocity'], ['channelPressure', 'Aftertouch'],
    ['expression', 'Expression'],
  ].map(([sourceType, label]) => ({ sourceType, label }));
  for (const [sourceType, items, key] of [
    ['macro', rack.macros, 'macroId'], ['lfo', rack.midiLfos, 'lfoId'],
    ['envelope', rack.envelopes, 'envelopeId'], ['mseg', rack.msegs, 'msegId'],
    ['random', rack.randomModulators, 'randomId'],
  ]) {
    for (const item of items) sources.push({ sourceType, sourceId: item[key], label: item.name || modulationLabels[sourceType] });
  }
  return sources;
}
