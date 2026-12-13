/**
 * chordArpPresets.js — the Chord Pad's and the Arp's built-in presets: the Components showcase's
 * fifteenth part (docs/design/component-presets.md, The Chord Pad and Arp), after the Crossfader, in the
 * library under Chord Pad and Arp.
 *
 *   Phase 1, what plays today: Attention, the whole control (either).
 *   Phase 2, drawn from what is played (utils/chordArpMotion.js): Chord (the Chord Pad), Walk (the Arp),
 *   Words (both), and Demo (each plays by itself in Preview).
 *
 * `type` is the control each is for, and the one the showcase puts it on; Attention fits either.
 * Refused with the reason where the control cannot show one (animationPresetModel.js,
 * chordArpRefuses): the needle wants the wheel, the strum and the lines the piano strip, a numeral a
 * pad of chords; what plays as a chord is taken wants a hand that may play it or a Demo; what plays as
 * a step is walked wants a Run or a Demo.
 *
 * Ids `ce:chordarp:<name>`, applied linked and carried by the panel as any other. All but Attention
 * are settings. Nothing in any of them is sent: the Demos are drawn, never played.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const CHORD_ARP_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole control' },
  { id: 'chord', label: 'Chord', note: 'a chord on the Chord Pad, as it is taken' },
  { id: 'walk', label: 'Walk', note: 'the Arp, step by step' },
  { id: 'words', label: 'Words', note: 'what is played, to read' },
  { id: 'demo', label: 'Demo', note: 'it plays by itself in Preview: drawn, never sent' },
]);

const PAD = 'ChordPad';
const ARP = 'Arp';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const padSet = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`ChordPad.${key}`, value])));
const arpSet = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Arp.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: PAD,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: PAD,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "play here"', type: PAD,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: PAD,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: PAD,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const CHORD = [
  { id: 'bloom', name: 'Bloom', how: 'a chord taken', what: 'the chord\'s pad blooms out as it is held', type: PAD, ...padSet({ bloom: true }) },
  { id: 'strum-light', name: 'Strum light', how: 'a chord taken', what: 'its keys light one by one, low to high', type: PAD, ...padSet({ strumLight: true }) },
  { id: 'needle', name: 'Needle', how: 'a chord taken', what: 'a needle in the hub turns to the chord held', type: PAD, ...padSet({ needle: true }) },
  { id: 'voice-lines', name: 'Voice lines', how: 'while held', what: 'lines from the chord\'s pad to each of its keys', type: PAD, ...padSet({ voiceLines: true }) },
];

const WALK = [
  { id: 'glide', name: 'Glide', how: 'as it walks', what: 'the head slides to the next step', type: ARP, ...arpSet({ glide: true }) },
  { id: 'comet', name: 'Comet', how: 'as it walks', what: 'the steps just played fade out behind it', type: ARP, ...arpSet({ comet: true }) },
  { id: 'step-pop', name: 'Step pop', how: 'as it walks', what: 'each step\'s cell pops as it plays', type: ARP, ...arpSet({ stepPop: true }) },
  { id: 'gate-light', name: 'Gate light', how: 'as it walks', what: 'a note lit for as long as its gate holds', type: ARP, ...arpSet({ gateLight: true }) },
];

const WORDS = [
  { id: 'chord-thrown', name: 'Chord thrown', how: 'a chord taken', what: 'the chord\'s name thrown up off its pad', type: PAD, ...padSet({ chordThrown: true }) },
  { id: 'roman-thrown', name: 'Roman thrown', how: 'a chord taken', what: 'its numeral in the key thrown up', type: PAD, ...padSet({ romanThrown: true }) },
  { id: 'note-thrown', name: 'Note thrown', how: 'as it walks', what: 'each note\'s name thrown up from its step', type: ARP, ...arpSet({ noteThrown: true }) },
];

const DEMO = [
  { id: 'progression', name: 'Progression', how: 'in Preview', what: 'four chords, a bar each; never in a plug-in', type: PAD, ...padSet({ demo: 'progression' }) },
  { id: 'walk', name: 'Walk', how: 'in Preview', what: 'it walks its notes, drawn; never in a plug-in', type: ARP, ...arpSet({ demo: 'walk' }) },
];

export const CHORD_ARP_PRESETS = buildComponentPresets({
  component: 'Chord Pad and Arp',
  prefix: 'chordarp',
  groups: CHORD_ARP_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, chord: CHORD, walk: WALK, words: WORDS, demo: DEMO },
});
