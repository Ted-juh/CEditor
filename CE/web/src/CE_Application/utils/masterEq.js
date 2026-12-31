/**
 * The master EQ as the dock draws it: its four points, what each may be set to (the limits of
 * MasterEqSettings::update in CE/core/rack/src/Settings.cpp) and the curve they make together.
 */
import { bellDb, shelfDb } from './builtInEffects.js';
import { graphicBands } from '../screen/graphicEq.js';

export const EQ_POINT_COLOURS = ['#e3b341', '#56b881', '#79b9ee', '#c78ae6'];
export const MASTER_EQ_BANDS = [
  { name: 'Low', hz: 100, q: 0.707 }, { name: 'Mid 1', hz: 500, q: 1 },
  { name: 'Mid 2', hz: 2500, q: 1 }, { name: 'High', hz: 10000, q: 0.707 }];
export const MASTER_EQ_LIMITS = {
  frequency: { low: 20, high: 20000, log: true }, gain: { low: -18, high: 18 },
  q: { low: 0.2, high: 10, log: true }, output: { low: -24, high: 12 } };
export const GRAPHIC_EQ_PRESETS = ['Flat', 'Warm', 'Presence', 'User 1', 'User 2'];

const clamp = (v, { low, high }) => Math.max(low, Math.min(high, v));
/** Rounded to what is worth hearing, so a drag does not leave 412.7731 Hz behind. */
export function eqValue(field, value) {
  const v = clamp(value, MASTER_EQ_LIMITS[field]);
  if (field === 'frequency') return Number(v.toPrecision(3));
  return Number(v.toFixed(field === 'q' ? 2 : 1));
}
export function eqPosition(field, value) {
  const { low, high, log } = MASTER_EQ_LIMITS[field];
  return log ? Math.log(value / low) / Math.log(high / low) : (value - low) / (high - low);
}
export function eqAt(field, position) {
  const { low, high, log } = MASTER_EQ_LIMITS[field];
  return eqValue(field, log ? low * (high / low) ** position : low + (high - low) * position);
}
export function eqText(field, value) {
  if (field === 'frequency') return hzText(value);
  if (field === 'q') return value.toFixed(2);
  return `${value > 0 ? '+' : ''}${(Math.abs(value) < 0.05 ? 0 : value).toFixed(1)} dB`;
}
export const hzText = (hz) => (hz >= 1000 ? `${Number((hz / 1000).toFixed(2))} kHz` : `${Math.round(hz)} Hz`);

/** What somebody types: "420", "2.6k", "2,6 kHz", "-3 dB". Null when it is not a number. */
export function readEqText(field, text) {
  const match = /^\s*([-+\u2212]?\d*[.,]?\d+)\s*(k)?/i.exec(text ?? '');
  if (!match) return null;
  const value = Number(match[1].replace(',', '.').replace('\u2212', '-')) * (field === 'frequency' && match[2] ? 1000 : 1);
  return Number.isFinite(value) ? eqValue(field, value) : null;
}

/** The four-point EQ at one frequency, in dB, its output trim left out: that is not tone. */
export const masterEqDb = (bands, hz) => bands.reduce((db, b, i) => db
  + (i === 0 || i === 3 ? shelfDb(hz, b.frequency, b.gain, b.q, i === 3) : bellDb(hz, b.frequency, b.gain, b.q)), 0);

/** The names under the graphic EQ's faders. */
export const graphicLabels = (count) => (count === 4 ? ['Bass', 'Low mids', 'High mids', 'Treble']
  : graphicBands[count].map((hz) => (hz >= 1000 ? `${hz / 1000}k` : String(hz))));
