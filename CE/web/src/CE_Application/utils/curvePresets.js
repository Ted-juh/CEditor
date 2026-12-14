/**
 * curvePresets.js — the Curve Display's built-in presets (docs/design/component-presets.md, The Curve
 * Display), after the Menu Bar, in the library under Curve Display.
 *
 *   Phase 1, what plays today: Attention, the whole display.
 *   Phase 2, drawn from what the curve is and what it did (utils/curveMotion.js): Curve, Dot, and one
 *   group for each thing it draws (Filter, EQ, Wave), and Demo (what it draws moves by itself in
 *   Preview).
 *
 * Refused with the reason where the display cannot show one (animationPresetModel.js, curveRefuses):
 * a Filter, EQ or Wave preset on a display drawing something else, and what plays under the hand on
 * one no hand can move or that shows no dot.
 *
 * Ids `ce:curve-display:<name>`, applied linked and carried by the panel as any other. All but
 * Attention are settings: how the display draws, not an animation laid over it. Nothing in any of them
 * is sent: a Demo moves the drawing, never the display's values or a control it follows.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const CURVE_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole display' },
  { id: 'curve', label: 'Curve', note: 'the curve itself, as the panel opens and as its shape changes' },
  { id: 'dot', label: 'Dot', note: 'under the hand, as a dot is pointed at, taken and dragged' },
  { id: 'filter', label: 'Filter', note: 'what a filter\'s curve says, lit: its peak, its cutoff, what it cuts' },
  { id: 'eq', label: 'EQ', note: 'an equaliser\'s bands, as one is taken, let go and crosses flat' },
  { id: 'wave', label: 'Wave', note: 'a waveform that runs' },
  { id: 'demo', label: 'Demo', note: 'it moves by itself in Preview: drawn, never sent; a hand takes over' },
]);

const CURVE = 'CurveDisplay';
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Curve.${key}`, value])));

const ATTENTION = [
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "shape the filter"', type: CURVE,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: CURVE,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const SHAPE = [
  { id: 'draw-on', name: 'Draw on', how: 'panel opens', what: 'the curve draws itself left to right, its fill with it', type: CURVE, ...set({ drawOn: true }) },
  { id: 'morph', name: 'Morph', how: 'its shape changes', what: 'a new shape is eased into, not jumped to', type: CURVE, ...set({ morphMs: 320 }) },
  { id: 'ghost', name: 'Ghost', how: 'its shape changes', what: 'the old shape stays faintly, then fades', type: CURVE, ...set({ ghost: true }) },
  { id: 'line-glow', name: 'Line glow', how: 'as it moves', what: 'the line brightens while the curve is changing', type: CURVE, ...set({ lineGlow: true }) },
];

const DOT = [
  { id: 'grow-under-hand', name: 'Grow under hand', how: 'a dot pointed at', what: 'the dot under the pointer grows, more while dragged', type: CURVE, ...set({ growHand: true }) },
  { id: 'ripple', name: 'Ripple', how: 'a dot taken', what: 'a ring spreads from the dot as it is taken', type: CURVE, ...set({ touchRipple: true }) },
  { id: 'guides', name: 'Guides', how: 'a dot dragged', what: 'lines from the dot to both axes as it moves', type: CURVE, ...set({ dragGuides: true }) },
  { id: 'drag-readout', name: 'Drag readout', how: 'a dot dragged', what: 'its frequency and amount beside it as it moves', type: CURVE, ...set({ dragReadout: true }) },
];

const FILTER = [
  { id: 'peak-glow', name: 'Peak glow', how: 'as it moves', what: 'the resonance peak lit by how tall it stands', type: CURVE, ...set({ peakGlow: true }) },
  { id: 'cutoff-line', name: 'Cutoff line', how: 'as it moves', what: 'a line down from the cutoff, its hertz at the foot', type: CURVE, ...set({ cutoffLine: true }) },
  { id: 'stop-band', name: 'Stop band', how: 'as it moves', what: 'the part the filter cuts away is shaded', type: CURVE, ...set({ stopBand: true }) },
];

const EQ = [
  { id: 'band-lit', name: 'Band lit', how: 'a band in hand', what: 'that band\'s own bell is lit under the curve', type: CURVE, ...set({ bandLit: true }) },
  { id: 'gain-thrown', name: 'Gain thrown', how: 'a band let go', what: 'its gain in dB thrown up from the dot', type: CURVE, ...set({ gainThrown: true }) },
  { id: 'flat-tick', name: 'Flat tick', how: 'a band crosses flat', what: 'a tick of light on the 0 dB line', type: CURVE, ...set({ flatTick: true }) },
];

const WAVE = [
  { id: 'scroll', name: 'Scroll', how: 'always', what: 'the waveform runs through the display', type: CURVE, ...set({ waveScroll: true }) },
  { id: 'scan-dot', name: 'Scan dot', how: 'always', what: 'a dot rides along the wave', type: CURVE, ...set({ scanDot: true }) },
  { id: 'level-breath', name: 'Level breath', how: 'as level changes', what: 'the shading swells with the level', type: CURVE, ...set({ levelBreath: true }) },
];

const DEMO = [
  { id: 'sweep', name: 'Sweep', how: 'in Preview', what: 'the cutoff swept up and down; never in a plug-in', type: CURVE, ...set({ demo: 'sweep' }) },
  { id: 'band-tour', name: 'Band tour', how: 'in Preview', what: 'each band lifted and dropped in turn; never in a plug-in', type: CURVE, ...set({ demo: 'tour' }) },
  { id: 'shape-cycle', name: 'Shape cycle', how: 'in Preview', what: 'the waveform steps through its shapes; never in a plug-in', type: CURVE, ...set({ demo: 'cycle' }) },
];

export const CURVE_PRESETS = buildComponentPresets({
  component: 'Curve Display',
  prefix: 'curve-display',
  groups: CURVE_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, curve: SHAPE, dot: DOT, filter: FILTER, eq: EQ, wave: WAVE, demo: DEMO },
});
