/**
 * splitZonePresets.js — the Zone Splitter's built-in presets: the Components showcase's thirty-first part
 * (docs/design/component-presets.md, The Split Zone), after the Harmoniser, in the library under SplitZone.
 *
 *   Phase 1, what plays today: Attention, the whole splitter.
 *   Phase 2, drawn from its notes and its zones (utils/splitZoneMotion.js): Route, Zones, and Demo (notes
 *   played, or the split dragged, by themselves in Preview).
 *
 * Refused with the reason where the splitter cannot show one (animationPresetModel.js, splitZoneRefuses):
 * what shows where a note goes wants a zone on; where a transposed note lands wants a zone that
 * transposes; what marks or drags a split point wants two zones that meet.
 *
 * Ids `ce:splitzone:<name>`, applied linked and carried by the panel as any other. All but Attention are
 * settings. Nothing in any of them is sent: the Demo's notes and splits are drawn, never routed.
 *
 * IMPORTS ONLY THE KIT, which imports only the format: the export tools and the showcase script read
 * these under plain Node.
 */
import { keyframes, ONCE_OPEN, buildComponentPresets } from './componentPresetKit.js';

export const SPLIT_ZONE_PRESET_GROUPS = Object.freeze([
  { id: 'attention', label: 'Attention', note: 'motion that calls the eye to the whole splitter' },
  { id: 'route', label: 'Route', note: 'where each note played goes' },
  { id: 'zones', label: 'Zones', note: 'the zones, their splits and what each is playing' },
  { id: 'demo', label: 'Demo', note: 'notes or splits moved by themselves in Preview: never sent; a hand takes over' },
]);

const SPLIT = 'SplitZone';
const FOREVER = { iterations: 'infinite' };
const SCRIPT = { type: 'script', from: ['*'], to: [] };
const BEAT = { type: 'beat', every: 1 };
const settings = (fields) => ({ fields, animations: {} });
const set = (fields) => settings(Object.fromEntries(Object.entries(fields).map(([key, value]) => [`SplitZone.${key}`, value])));

const ATTENTION = [
  {
    id: 'pulse', name: 'Pulse', how: 'always', what: 'swells and settles, again and again', type: SPLIT,
    animations: { pulse: keyframes('pulse', ONCE_OPEN, '', [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.04 }, { at: 1, scale: 1 }], 1600, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'breathe', name: 'Breathe', how: 'always', what: 'fades a little and back, slowly', type: SPLIT,
    animations: { breathe: keyframes('breathe', ONCE_OPEN, '', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.6 }, { at: 1, opacity: 1 }], 2400, { easing: 'inOutSine', ...FOREVER }) },
  },
  {
    id: 'look-here', name: 'Look here', how: 'a script plays it', what: 'jumps, as a panel says "split the keys here"', type: SPLIT,
    animations: { lookHere: keyframes('lookHere', SCRIPT, '', [{ at: 0, y: 0 }, { at: 0.3, y: -10 }, { at: 0.55, y: 0 }, { at: 0.75, y: -3 }, { at: 1, y: 0 }], 700, { easing: 'outQuad' }) },
  },
  {
    id: 'pop-in', name: 'Pop in', how: 'panel opens', what: 'grows in from nothing as the panel opens', type: SPLIT,
    animations: { popIn: keyframes('popIn', ONCE_OPEN, '', [{ at: 0, scale: 0.2, opacity: 0 }, { at: 0.6, scale: 1.05, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], 560, { easing: 'outQuad' }) },
  },
  {
    id: 'beat-pulse', name: 'Beat pulse', how: 'transport beat', what: 'pulses on each beat while the transport plays', type: SPLIT,
    animations: { beatPulse: keyframes('beatPulse', BEAT, '', [{ at: 0, scale: 1 }, { at: 0.2, scale: 1.04 }, { at: 1, scale: 1 }], 280, { easing: 'outQuad' }) },
  },
];

const ROUTE = [
  { id: 'lines', name: 'Lines', how: 'a key held', what: 'a line from each key up to the zone it is in', type: SPLIT, ...set({ routeLines: true }) },
  { id: 'band-flash', name: 'Band flash', how: 'a note played', what: 'the zone\'s band flashing as it takes a note', type: SPLIT, ...set({ bandFlash: true }) },
  { id: 'channel-thrown', name: 'Channel thrown', how: 'a note played', what: 'the zone\'s channel and shift thrown up', type: SPLIT, ...set({ channelThrown: true }) },
  { id: 'landing', name: 'Landing', how: 'a key held', what: 'the key a transposed note lands on, ringed', type: SPLIT, ...set({ landing: true }) },
];

const ZONES = [
  { id: 'edges', name: 'Edges', how: 'always', what: 'the split points marked, ready to drag', type: SPLIT, ...set({ edgeMarks: true }) },
  { id: 'tint', name: 'Tint', how: 'always', what: 'each zone\'s keys tinted its colour', type: SPLIT, ...set({ zoneTint: true }) },
  { id: 'counts', name: 'Counts', how: 'a key held', what: 'each band counting the notes it plays', type: SPLIT, ...set({ bandCounts: true }) },
];

const DEMO = [
  { id: 'play', name: 'Play', how: 'in Preview', what: 'a hand plays across the zones; never sent', type: SPLIT, ...set({ demo: 'play' }) },
  { id: 'split', name: 'Split', how: 'in Preview', what: 'a hand drags the split back and forth; drawn', type: SPLIT, ...set({ demo: 'split' }) },
];

export const SPLIT_ZONE_PRESETS = buildComponentPresets({
  component: 'SplitZone',
  prefix: 'splitzone',
  groups: SPLIT_ZONE_PRESET_GROUPS,
  byGroup: { attention: ATTENTION, route: ROUTE, zones: ZONES, demo: DEMO },
});
