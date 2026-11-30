/**
 * matrixPresets.js — the Mod Matrix's built-in presets: the Components showcase's eighteenth part
 * (docs/design/component-presets.md, The Matrix), after the Transport, in the library under Matrix.
 *
 *   Phase 1, what plays today: Attention, the whole matrix.
 *   Phase 2, drawn from its routes and the hand on them (utils/matrixMotion.js): Routes, Hand, and Demo
 *   (the amounts moving by themselves in Preview).
 *
 * Refused with the reason where the matrix cannot show one (animationPresetModel.js, matrixRefuses):
 * what plays under the hand wants a hand that may drag a cell; the sums and the sources' pulses want the
 * labels they sit beside.
 *
 * Ids `ce:matrix:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo moves the amounts drawn, never the ones its ports
 * send.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const MATRIX_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole matrix' },
  { id: 'routes', label: 'Routes', note: 'what goes where, and how much' },
  { id: 'hand', label: 'Hand', note: 'a cell as it is changed, by a hand or from outside' },
  { id: 'demo', label: 'Demo', note: 'the amounts moving by themselves in Preview: drawn, never sent; a hand takes over' },
]);

const MATRIX = 'Matrix';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Matrix.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: MATRIX,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: MATRIX,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "route it here"', type: MATRIX,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: MATRIX,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: MATRIX,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const ROUTES = [
  { id: 'route-pulse', name: 'Route pulse', how: 'always', what: 'a pulse along each route, faster the deeper', type: MATRIX, ...set({ routePulse: true }) },
  { id: 'cell-glow', name: 'Cell glow', how: 'always', what: 'each cell glows as deep as its route', type: MATRIX, ...set({ cellGlow: true }) },
  { id: 'source-pulse', name: 'Source pulse', how: 'always', what: 'each source\'s name pulses at a rate of its own', type: MATRIX, ...set({ sourcePulse: true }) },
  { id: 'destination-sum', name: 'Destination sum', how: 'always', what: 'under each destination, how much reaches it', type: MATRIX, ...set({ destinationSum: true }) },
];

const HAND = [
  { id: 'value-thrown', name: 'Value thrown', how: 'let go', what: 'the amount thrown up as a hand lets go of a cell', type: MATRIX, ...set({ valueThrown: true }) },
  { id: 'active-halo', name: 'Active halo', how: 'while held', what: 'the cell held, its row and its column lit', type: MATRIX, ...set({ activeHalo: true }) },
  { id: 'change-flash', name: 'Change flash', how: 'set from outside', what: 'a cell set by a script or the synth flashes', type: MATRIX, ...set({ changeFlash: true }) },
];

const DEMO = [
  { id: 'sweep', name: 'Sweep', how: 'in Preview', what: 'each route breathes; drawn, never in a plug-in', type: MATRIX, ...set({ demo: 'sweep' }) },
  { id: 'patch', name: 'Patch', how: 'in Preview', what: 'routes patched in and out in turn; never in a plug-in', type: MATRIX, ...set({ demo: 'patch' }) },
];

export const MATRIX_PRESETS = buildComponentPresets({
  component: 'Matrix',
  prefix: 'matrix',
  groups: MATRIX_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, routes: ROUTES, hand: HAND, demo: DEMO },
});
