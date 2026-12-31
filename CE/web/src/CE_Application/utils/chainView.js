/**
 * What the Chain tab says about a part's blocks: a module's name in a few words, whether it is
 * on, and which of a plug-in's settings the dock shows.
 */
import { RATE_CHOICES } from './arpLane.js';
import { shapeLabel } from './chordBuilder.js';
import { HUMANIZE_FEELS, humanizeFeelOf, beatsToMs } from './noteModuleViews.js';

const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const STRUM_LABELS = {
  ascending: 'low → high', descending: 'high → low', alternate: 'alternate',
  'outside in': 'outside → in', 'inside out': 'inside → out', random: 'harp scatter',
};
const MPE_FORMAT_LABELS = {
  mpe: 'MPE', 'poly aftertouch': 'Poly AT', 'channel pressure': 'Channel AT', cc: 'CC',
};

/** Beats as a musician reads them. Everything in these modules is timed in beats rather
    than milliseconds — a strum that is right at 90bpm is wrong at 160 — so the labels have
    to be musical too, or the numbers mean nothing on the way in. */
export const BEAT_CHOICES = [
  [0.0625, '1/64'], [0.125, '1/32'], [0.25, '1/16'], [0.375, '1/16.'],
  [0.5, '1/8'], [0.75, '1/8.'], [1, '1/4'], [1.5, '1/4.'], [2, '1/2'], [4, 'bar'],
];
export const beatLabel = (beats) =>
  BEAT_CHOICES.find(([value]) => Math.abs(value - beats) < 1e-6)?.[1]
    ?? `${Number(beats).toFixed(3).replace(/0+$/, '').replace(/\.$/, '')} beats`;

/** The key a module plays in: the part's song key when it follows it, else its own. */
export const songKeyOf = (slot, part) => (slot.fx.followSongKey
  ? { root: part.keyRoot, scale: part.keyScale } : { root: slot.fx.scaleRoot, scale: slot.fx.scaleType });

/** What a slot is doing, in a few words, so a collapsed chain still reads. */
export function moduleSummary(slot, part, tempo = 120) {
  if (['arp', 'sequencer'].includes(slot.type))
    return slot.arp.enabled
      ? [slot.arp.mode === 'pattern' ? 'drawn' : slot.arp.mode,
         `${RATE_CHOICES.find(([n]) => n === slot.arp.stepsPerBeat)?.[1] ?? `${slot.arp.stepsPerBeat}/beat`}`
           + (slot.arp.feel === 'triplet' ? 'T' : slot.arp.feel === 'dotted' ? '.' : ''),
         `${slot.arp.octaves} oct`,
         ...(slot.arp.ratchetPattern.some((n) => n > 1) ? ['repeats'] : []),
         ...(slot.arp.latch ? ['latched'] : [])].join(' · ')
      : 'off';
  if (slot.type === 'key') {
    const key = songKeyOf(slot, part);
    const parts = [`${NOTE_NAMES[key.root]} ${key.scale}${slot.fx.followSongKey ? '' : ' (own)'}`];
    if (slot.fx.transpose) parts.push(`${slot.fx.transpose > 0 ? '+' : ''}${slot.fx.transpose} ${slot.fx.transposeMode === 'diatonic' ? 'steps' : 'st'}`);
    parts.push(!slot.fx.constrainToScale ? 'all notes' : slot.fx.scaleFold === 'drop' ? 'drops others' : 'snaps');
    return parts.join(' · ');
  }
  if (slot.type === 'chord') {
    const follows = slot.fx.chordFollow && slot.fx.chord !== 'off';
    const maps = slot.fx.chordKeyMap && slot.fx.keyMap.length > 0;
    const pads = slot.fx.chordPads && slot.fx.padMap.some((p) => p >= 0);
    const steps = slot.fx.chordProgression && slot.fx.progression.length > 0;
    if (!follows && !maps && !pads && !steps) return 'off';
    const details = [];
    if (follows) {
      details.push(`follow ${shapeLabel(slot.fx.chord)}`);
      if (slot.fx.chordInversion > 0) details.push(`inv ${slot.fx.chordInversion}`);
      if (slot.fx.chordVoicing !== 'close') details.push(slot.fx.chordVoicing);
      if (slot.fx.chordVoiceLeading) details.push('voice lead');
    }
    if (maps) details.push(`${slot.fx.keyMap.length} mapped ${slot.fx.keyMap.length === 1 ? 'key' : 'keys'}`);
    if (pads) details.push(`${slot.fx.padMap.filter((p) => p >= 0).length} pads`);
    if (steps) details.push(`${slot.fx.progression.length}-step progression`);
    return details.join(' · ');
  }
  if (slot.type === 'velocity') {
    if (slot.fx.velocityFixed > 0) return `fixed ${slot.fx.velocityFixed}`;
    const shaped = slot.fx.velocityCurve !== 'linear'
      || slot.fx.velocityInputMin !== 1 || slot.fx.velocityInputMax !== 127
      || slot.fx.velocityOutputMin !== 1 || slot.fx.velocityOutputMax !== 127;
    const velocity = shaped ? slot.fx.velocityCurve : `× ${slot.fx.velocityScale}`;
    return slot.fx.expressionEnabled ? `${velocity} · + expression` : velocity;
  }
  // The later note modules. Each says "off" in the state that changes nothing, because a
  // module that is doing nothing should say so rather than look configured.
  if (slot.type === 'echo')
    return slot.mod.echoRepeats === 0 ? 'off'
      : `${slot.mod.echoRepeats}× · ${beatLabel(slot.mod.echoStepBeats)}`
        + (slot.mod.echoFeel === 'dotted' ? ' dotted' : slot.mod.echoFeel === 'triplet' ? ' triplet' : '')
        + (slot.mod.echoTranspose ? ` · ${slot.mod.echoTranspose > 0 ? '+' : ''}${slot.mod.echoTranspose}`
           + (slot.mod.echoScaleClimb ? ' steps' : 'st') : '');
  if (slot.type === 'strum')
    return slot.mod.strumBeats === 0 ? 'off'
      : `${beatLabel(slot.mod.strumBeats)} · ${STRUM_LABELS[slot.mod.strumPattern] ?? slot.mod.strumPattern}`;
  if (slot.type === 'humanize')
    return slot.mod.humanizeTimingBeats === 0 && slot.mod.humanizeVelocity === 0
        && slot.mod.humanizeGatePercent === 0 ? 'off'
      : (HUMANIZE_FEELS.find((f) => f.id === humanizeFeelOf({ timing: slot.mod.humanizeTimingBeats,
            velocity: slot.mod.humanizeVelocity, gate: slot.mod.humanizeGatePercent }))?.label
          ?? `${beatsToMs(slot.mod.humanizeTimingBeats, tempo)} ms · ±${slot.mod.humanizeVelocity} vel`)
        + (slot.mod.humanizeGatePercent ? ` · ±${slot.mod.humanizeGatePercent}% gate` : '')
        + (slot.mod.humanizePreserveChords ? ' · chord lock' : '')
        + (slot.mod.humanizeProtectBeats ? ' · beat anchors' : '');
  if (slot.type === 'chance')
    return (slot.mod.chance >= 1 ? 'every note' : `${Math.round(slot.mod.chance * 100)}%`)
      + (slot.mod.chance < 1 && slot.mod.chanceKeepDownbeats ? ' · beats kept' : '')
      + (slot.mod.chance < 1 && slot.mod.chanceSoftFirst ? ' · soft first' : '');
  if (slot.type === 'length')
    return slot.mod.legato ? 'legato'
      : slot.mod.lengthBeats === 0 ? 'as played'
      : `${slot.mod.lengthMode === 'fixed' ? '' : `${slot.mod.lengthMode} `}${beatLabel(slot.mod.lengthBeats)}`;
  if (slot.type === 'latch')
    return slot.mod.latchOn
      ? `holding · ${slot.mod.latchMode === 'add' ? 'adds' : slot.mod.latchMode === 'toggle' ? 'toggles' : 'replaces'}`
        + (slot.mod.latchPedalRelease ? ' · pedal lets go' : '')
      : 'off';
  if (slot.type === 'mpe')
    return slot.mod.mpeEnabled
      ? `${MPE_FORMAT_LABELS[slot.mod.mpeInput]} → ${MPE_FORMAT_LABELS[slot.mod.mpeOutput]}`
      : 'off';
  if (slot.type === 'articulation')
    return slot.mod.articulationEnabled
      ? `${slot.mod.articulations.length} mapped`
      : 'off';
  return 'transpose · scale · chord · velocity';
}

/** What each of HoSTage's own effects does, for the same list. */
export const EFFECT_HINTS = {
  'hostage.builtin.reverb': 'Puts the sound in a room or a hall',
  'hostage.builtin.delay': 'Echoes, in time with the song',
  'hostage.builtin.compressor': 'Evens out loud and soft',
  'hostage.builtin.eq': 'Lows, mids and highs, up or down',
};

/** What each note module does, for the list you add one from. */
export const MODULE_HINTS = {
  arp: 'Plays a held chord one note at a time',
  sequencer: 'Plays a melody you draw',
  key: 'Transposes, and keeps notes in the key',
  chord: 'One key plays a chord',
  velocity: 'Shapes how hard you play',
  drumMap: 'Sends each key to another note',
  echo: 'Repeats your notes',
  strum: 'Spreads a chord like a guitar',
  humanize: 'Small differences in timing and touch',
  chance: 'Leaves some notes out',
  length: 'Sets how long notes last',
  latch: 'Holds notes after you let go',
  mpe: 'Changes one kind of pressure into another',
  articulation: 'Picks the playing style by key',
};

// The modules that have a switch of their own beside the chain's bypass. The dock shows one
// switch: on means the module is in the chain AND running.
const ownSwitch = (slot) => (['arp', 'sequencer'].includes(slot.type) ? ['arp', 'enabled']
  : slot.type === 'mpe' ? ['mod', 'mpeEnabled']
  : slot.type === 'articulation' ? ['mod', 'articulationEnabled'] : null);

export function moduleOn(slot) {
  const own = ownSwitch(slot);
  return !slot.bypassed && (!own || slot[own[0]][own[1]] === true);
}

/** The writes that turn a module on or off: { bypassed?, options? }, only what must change. */
export function moduleSwitch(slot, on) {
  const own = ownSwitch(slot);
  if (!on) return { bypassed: true };
  return {
    ...(slot.bypassed ? { bypassed: false } : {}),
    ...(own && slot[own[0]][own[1]] !== true ? { options: { [own[1]]: true } } : {}),
  };
}

/** How many of a plug-in's settings the dock shows: three rows of six. */
export const DOCK_PARAMETERS = 18;

/**
 * The ids of the settings to show for a plug-in, in order: the starred ones, then any just
 * moved in the plug-in's own window, then what was already showing, then the plug-in's first
 * ones. `shown` is what the dock shows now, so a setting never moves because you moved it.
 */
export function dockParameterIds(parameters, favourites = [], touched = [], shown = [], limit = DOCK_PARAMETERS) {
  // Ids that start with "@" are the part's own mixer and bypass, not the plug-in's.
  const known = new Set(parameters.filter((p) => !String(p.id).startsWith('@')).map((p) => p.id));
  const already = new Set(shown);
  const ids = new Set([...favourites, ...touched.filter((id) => !already.has(id)), ...shown, ...known]
    .filter((id) => known.has(id)));
  return [...ids].slice(0, limit);
}

// Levels are linear underneath (1 = unity); people read them in dB.
export const LEVEL_OFF = -60;
export const levelToDb = (v, top = 6) => (v <= 0.001 ? LEVEL_OFF
  : Math.max(LEVEL_OFF, Math.min(top, Math.round(20 * Math.log10(v) * 10) / 10)));
export const dbToLevel = (db) => (db <= LEVEL_OFF ? 0 : Math.pow(10, db / 20));
export const dbLabel = (db) => (db <= LEVEL_OFF ? 'off' : `${db > 0 ? '+' : ''}${db.toFixed(1)} dB`);
