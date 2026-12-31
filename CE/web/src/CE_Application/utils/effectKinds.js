/**
 * What kind of effect a plug-in is, so the list you add one from can show only the reverbs.
 *
 * The scan stores what each format says of itself: VST3's "Fx|Reverb", CLAP's "Fx|equalizer|stereo",
 * LV2's "Fx|CompressorPlugin". Many plug-ins say nothing more than "Fx"; their name decides then.
 */
export const EFFECT_KINDS = [
  { id: 'reverb', label: 'Reverb', says: /reverb/, named: /verb|\bplate\b|\bhall\b/ },
  { id: 'delay', label: 'Delay', says: /delay|echo/, named: /delay|echo/ },
  { id: 'eq', label: 'EQ', says: /\beq\b|eqplugin|equali[sz]er/, named: /\w*eq\b|equali[sz]/ },
  { id: 'dynamics', label: 'Dynamics', says: /dynamics|compressor|limiter|\bgate|gateplugin|expander|transient|de-?esser/,
    named: /\bcomp\b|compress|limit|\bgate\b|dynamic|transient|de-?ess/ },
  { id: 'modulation', label: 'Modulation', says: /modulat|chorus|flanger|phaser|tremolo|vibrato/,
    named: /chorus|flang|phaser|tremolo|vibrato|rotary|leslie/ },
  { id: 'distortion', label: 'Distortion', says: /distort|waveshaper|saturat/, named: /distort|overdrive|satur|fuzz|crush|\bamp\b/ },
  { id: 'filter', label: 'Filter', says: /filter/, named: /filter|\bwah\b/ },
  { id: 'pitch', label: 'Pitch', says: /pitch/, named: /pitch|harmoni[sz]|vocoder|\btune\b/ },
];

export function effectKindOf(effect) {
  const category = String(effect?.category ?? '').toLowerCase();
  const name = String(effect?.name ?? '').toLowerCase();
  return (EFFECT_KINDS.find((kind) => kind.says.test(category))
    ?? EFFECT_KINDS.find((kind) => kind.named.test(name)))?.id ?? 'other';
}

/** The kinds this list holds, in one fixed order, with how many of each. */
export function effectKindsIn(effects) {
  const counts = new Map();
  for (const effect of effects) counts.set(effectKindOf(effect), (counts.get(effectKindOf(effect)) ?? 0) + 1);
  return [...EFFECT_KINDS, { id: 'other', label: 'Other' }].filter((kind) => counts.has(kind.id))
    .map((kind) => ({ id: kind.id, label: kind.label, count: counts.get(kind.id) }));
}
