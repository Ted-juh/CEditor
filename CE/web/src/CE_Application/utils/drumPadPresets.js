/**
 * drumPadPresets.js — the Drum Pads' built-in presets: the Components showcase's thirteenth part
 * (docs/design/component-presets.md, The Drum Pads), after the pitch and mod wheels, in the library
 * under Drum Pads.
 *
 *   Phase 1, what plays today: Attention, the whole grid.
 *   Phase 2, drawn from what the pads are struck with (utils/drumPadMotion.js): Strike, Light, Roll
 *   (rolls and flams), Words, and Demo (a groove struck by itself in Preview).
 *
 * Refused with the reason where the grid cannot show one (animationPresetModel.js, drumPadRefuses):
 * nothing strikes a grid no hand may play and no Demo plays; a roll's strobe wants something that
 * rolls, a flam's ghost a corner that flams, the snuff a choke group, the light a velocity that varies,
 * the ticker a header.
 *
 * Ids `ce:drumpads:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings: how the pads draw, not an animation laid over them. Nothing in any of them is sent: the
 * Demo's strikes are drawn, never played.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const DRUM_PAD_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole grid' },
  { id: 'strike', label: 'Strike', note: 'a pad as it is struck' },
  { id: 'light', label: 'Light', note: 'light that shows how hard, how lately and how often' },
  { id: 'roll', label: 'Roll', note: 'a roll\'s restrikes and a flam\'s grace note' },
  { id: 'words', label: 'Words', note: 'what was struck, to read' },
  { id: 'demo', label: 'Demo', note: 'a groove struck by itself in Preview: drawn, never sent; a hand takes over' },
]);

const PADS = 'DrumPads';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`DrumPads.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: PADS,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: PADS,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "play these"', type: PADS,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: PADS,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: PADS,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const STRIKE = [
  { id: 'flash', name: 'Flash', how: 'as it is struck', what: 'the pad lights white and fades, not just on and off', type: PADS, ...set({ flash: true }) },
  { id: 'ripple', name: 'Ripple', how: 'as it is struck', what: 'a ring spreads from where the pad was struck', type: PADS, ...set({ ripple: true }) },
  { id: 'press', name: 'Press', how: 'as it is struck', what: 'the pad sinks under the hit and springs back', type: PADS, ...set({ press: true }) },
  { id: 'splash', name: 'Splash', how: 'as it is struck', what: 'its light spills onto the pads around it', type: PADS, ...set({ splash: true }) },
];

const LIGHT = [
  { id: 'velocity-light', name: 'Velocity light', how: 'while held', what: 'a pad lit as brightly as it was struck', type: PADS, ...set({ velocityLight: true }) },
  { id: 'afterglow', name: 'Afterglow', how: 'let go', what: 'a pad stays warm a moment after it is let go', type: PADS, ...set({ afterglow: true }) },
  { id: 'heat', name: 'Heat', how: 'over time', what: 'pads warm by how often they are struck, and cool', type: PADS, ...set({ heat: true }) },
  { id: 'choke-snuff', name: 'Choke snuff', how: 'choked', what: 'a pad cut by its choke group is pinched out', type: PADS, ...set({ chokeSnuff: true }) },
];

const ROLL = [
  { id: 'roll-strobe', name: 'Roll strobe', how: 'as it rolls', what: 'each restrike of a roll strobes the pad', type: PADS, ...set({ rollStrobe: true }) },
  { id: 'flam', name: 'Flam', how: 'a flam', what: 'the grace note a ghost of the pad, just before the hit', type: PADS, ...set({ flamFlash: true }) },
];

const WORDS = [
  { id: 'name-thrown', name: 'Name thrown', how: 'as it is struck', what: 'the drum\'s name thrown up off the pad', type: PADS, ...set({ nameThrown: true }) },
  { id: 'velocity-thrown', name: 'Velocity thrown', how: 'as it is struck', what: 'how hard, thrown up from where it was struck', type: PADS, ...set({ velocityThrown: true }) },
  { id: 'header-ticker', name: 'Header ticker', how: 'as it is struck', what: 'the last hit slides into the header', type: PADS, ...set({ headerTicker: true }) },
];

const DEMO = [
  { id: 'rock', name: 'Rock', how: 'in Preview', what: 'a rock beat with a fill; drawn, never in a plug-in', type: PADS, ...set({ demo: 'rock' }) },
  { id: 'breakbeat', name: 'Breakbeat', how: 'in Preview', what: 'a broken beat with ghost notes; never in a plug-in', type: PADS, ...set({ demo: 'breakbeat' }) },
  { id: 'four-on-the-floor', name: 'Four on the floor', how: 'in Preview', what: 'a kick on every beat, hats between; never in a plug-in', type: PADS, ...set({ demo: 'four' }) },
];

export const DRUM_PAD_PRESETS = buildComponentPresets({
  component: 'Drum Pads',
  prefix: 'drumpads',
  groups: DRUM_PAD_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, strike: STRIKE, light: LIGHT, roll: ROLL, words: WORDS, demo: DEMO },
});
