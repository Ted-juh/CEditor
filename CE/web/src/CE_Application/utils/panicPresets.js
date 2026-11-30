/**
 * panicPresets.js — the Panic button's built-in presets: the Components showcase's thirty-fourth part
 * (docs/design/component-presets.md, The Panic), after the Numpad, in the library under Panic.
 *
 *   Phase 1, what plays today: Attention, the whole button.
 *   Phase 2, drawn from it waiting and firing (utils/panicMotion.js): Alarm, Fire, and Demo (a fire drill in
 *   Preview).
 *
 * Nothing is refused: every Panic button fires on Esc, editable or not, so what plays as it fires always
 * has something to play on.
 *
 * Ids `ce:panic:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Drill presses the button drawn, never the one that sends.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const PANIC_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole button' },
  { id: 'alarm', label: 'Alarm', note: 'the button waiting, armed' },
  { id: 'fire', label: 'Fire', note: 'the button firing, and what it reached' },
  { id: 'demo', label: 'Demo', note: 'a fire drill in Preview: never sent; a real press takes over' },
]);

const PANIC = 'Panic';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`Panic.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: PANIC,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: PANIC,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "stuck? press here"', type: PANIC,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: PANIC,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: PANIC,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const ALARM = [
  { id: 'hazard', name: 'Hazard', how: 'always', what: 'hazard stripes running round the border', type: PANIC, ...set({ hazard: true }) },
  { id: 'beacon', name: 'Beacon', how: 'always', what: 'a beacon glowing slowly, armed', type: PANIC, ...set({ beacon: true }) },
  { id: 'scope-ticks', name: 'Scope ticks', how: 'always', what: 'a tick for each channel it will silence', type: PANIC, ...set({ scopeTicks: true }) },
];

const FIRE = [
  { id: 'shockwave', name: 'Shockwave', how: 'fired', what: 'a shockwave spreading from it as it fires', type: PANIC, ...set({ shockwave: true }) },
  { id: 'sweep', name: 'Sweep', how: 'fired', what: 'the channels lit one by one as it sends', type: PANIC, ...set({ channelSweep: true }) },
  { id: 'sent-tick', name: 'Sent tick', how: 'fired', what: 'a tick and "sent" after it fires, fading', type: PANIC, ...set({ sentTick: true }) },
];

const DEMO = [
  { id: 'drill', name: 'Drill', how: 'in Preview', what: 'a hand presses it now and then; never sent', type: PANIC, ...set({ demo: 'drill' }) },
];

export const PANIC_PRESETS = buildComponentPresets({
  component: 'Panic',
  prefix: 'panic',
  groups: PANIC_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, alarm: ALARM, fire: FIRE, demo: DEMO },
});
