/**
 * joystickPresets.js — the XY pad's built-in presets: the Components showcase's tenth part
 * (docs/design/component-presets.md, The XY pad), after the Envelope, in the library under XY pad.
 *
 *   Phase 1, what plays today: Attention, the whole pad.
 *   Phase 2, drawn from what the pad and the hand are doing (utils/joystickMotion.js): Puck (under the
 *   hand), Trail (behind it, by time), Field (the pad itself), Corners (the four blends it sends),
 *   Readout (its values, named) and Demo (it moves by itself in Preview).
 *
 * Ids `ce:joystick:<name>`, applied linked and carried by the panel as any other. All but Attention
 * are settings, as the Envelope's are: how the pad draws, not an animation laid over it. Nothing in
 * any of them is sent: the demo moves the drawn puck, never the values its ports send.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const JOYSTICK_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole pad' },
  { id: 'puck', label: 'Puck', note: 'the puck under the hand' },
  { id: 'trail', label: 'Trail', note: 'what the puck leaves behind it as it moves' },
  { id: 'field', label: 'Field', note: 'the pad itself: its grid, its quadrants, as it opens' },
  { id: 'corners', label: 'Corners', note: 'the four corner blends the pad sends, shown' },
  { id: 'readout', label: 'Readout', note: 'its values, where the eye already is' },
  { id: 'demo', label: 'Demo', note: 'it moves by itself in Preview: drawn, never sent; a hand takes over' },
]);

const PAD = 'VectorJoystick';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const trail = (style) => settings({ 'Joystick.showTrail': true, 'Joystick.trailStyle': style });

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
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "move this"', type: PAD,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: PAD,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: PAD,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.05 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const PUCK = [
  { id: 'grow-under-hand', name: 'Grow under hand', how: 'the pointer over it', what: 'the puck grows under the pointer, and stays grown while it is dragged', type: PAD, ...settings({ 'Joystick.growHand': true }) },
  { id: 'touch-ripple', name: 'Touch ripple', how: 'a touch', what: 'a ring spreads from where the pad is touched', type: PAD, ...settings({ 'Joystick.touchRipple': true }) },
  { id: 'held-glow', name: 'Held glow', how: 'while held', what: 'the puck glows, breathing slowly, for as long as it is held', type: PAD, ...settings({ 'Joystick.heldGlow': true }) },
  { id: 'stretch', name: 'Stretch', how: 'a fast move', what: 'the puck stretches along its way as it moves fast, round again when it stops', type: PAD, ...settings({ 'Joystick.stretch': true }) },
  { id: 'settle', name: 'Settle', how: 'let go', what: 'a small bounce as the puck comes to rest', type: PAD, ...settings({ 'Joystick.settle': true }) },
];

const TRAIL = [
  { id: 'comet', name: 'Comet', how: 'as it moves', what: 'a tail that thins and fades behind the puck', type: PAD, ...trail('comet') },
  { id: 'ribbon', name: 'Ribbon', how: 'as it moves', what: 'a ribbon as wide as the puck, tapering away', type: PAD, ...trail('ribbon') },
  { id: 'dots', name: 'Dots', how: 'as it moves', what: 'dots dropped along its way, fading', type: PAD, ...trail('dots') },
  { id: 'echo', name: 'Echo', how: 'as it moves', what: 'ghosts of the puck where it just was', type: PAD, ...trail('echo') },
  { id: 'ink', name: 'Ink', how: 'as it moves', what: 'the path it drew stays a while, then fades', type: PAD, ...trail('ink') },
];

const FIELD = [
  { id: 'lit-grid', name: 'Lit grid', how: 'as it moves', what: 'the grid lines near the puck light up', type: PAD, ...settings({ 'Joystick.litGrid': true }) },
  { id: 'grid-ripple', name: 'Grid ripple', how: 'a touch', what: 'a ripple runs across the grid from a touch', type: PAD, ...settings({ 'Joystick.gridRipple': true }) },
  { id: 'quadrant-tint', name: 'Quadrant tint', how: 'as it moves', what: 'the quadrant the puck is in is tinted', type: PAD, ...settings({ 'Joystick.quadrantTint': true }) },
  { id: 'draw-on', name: 'Draw on', how: 'panel opens', what: 'the frame, the grid and the crosshair draw themselves in, then the puck pops in', type: PAD, ...settings({ 'Joystick.drawOn': true }) },
];

const CORNERS = [
  { id: 'corner-weights', name: 'Corner weights', how: 'as it moves', what: 'each corner\'s mark and letter grow with its share of the blend', type: PAD, ...settings({ 'Joystick.cornerWeights': true }) },
  { id: 'nearest-corner', name: 'Nearest corner', how: 'a new corner nearest', what: 'the nearest corner is lit, and its name thrown as it changes', type: PAD, ...settings({ 'Joystick.nearestCorner': true }) },
  { id: 'blend-readout', name: 'Blend readout', how: 'as it moves', what: 'each corner\'s share of the blend, in per cent', type: PAD, ...settings({ 'Joystick.blendReadout': true }) },
];

const READOUT = [
  { id: 'coordinates', name: 'Coordinates', how: 'as it moves', what: 'X and Y beside the puck, as the ports send them', type: PAD, ...settings({ 'Joystick.coordinates': true }) },
  { id: 'rulers', name: 'Rulers', how: 'as it moves', what: 'X and Y where the crosshair meets the edges', type: PAD, ...settings({ 'Joystick.rulers': true }) },
  { id: 'values-thrown', name: 'Values thrown', how: 'let go', what: 'X and Y thrown up from the puck as the hand lets go', type: PAD, ...settings({ 'Joystick.throwValues': true }) },
  { id: 'axis-names', name: 'Axis names', how: 'always', what: 'the axes named along the edges: its own names, else what they are bound to', type: PAD, ...settings({ 'Joystick.axisNames': true }) },
];

const DEMO = [
  { id: 'circle', name: 'Circle', how: 'in Preview', what: 'the puck goes round in a circle by itself; never in a plug-in', type: PAD, ...settings({ 'Joystick.demo': 'circle' }) },
  { id: 'figure-eight', name: 'Figure eight', how: 'in Preview', what: 'the puck draws a figure eight; never in a plug-in', type: PAD, ...settings({ 'Joystick.demo': 'figure8' }) },
  { id: 'scribble', name: 'Scribble', how: 'in Preview', what: 'the puck wanders and never repeats; never in a plug-in', type: PAD, ...settings({ 'Joystick.demo': 'scribble' }) },
];

export const JOYSTICK_PRESETS = buildComponentPresets({
  component: 'XY pad',
  prefix: 'joystick',
  groups: JOYSTICK_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, puck: PUCK, trail: TRAIL, field: FIELD, corners: CORNERS, readout: READOUT, demo: DEMO },
});
