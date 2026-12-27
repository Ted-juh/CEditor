// valueDisplayScale.js — the number on the wire is not always the number a person reads.
//
// THE PROBLEM, in the form it actually arrived. The GAIA's Octave Shift is stored 61..67 and its
// front panel reads -3..+3. Arpeggio Octave Range is the same. Every MFX parameter is stored
// 12768..52768 and reads -20000..+20000. A control bound to one of those showed 64 where the
// instrument shows 0 — not wrong by a rounding, wrong by a constant, on every bipolar parameter the
// machine has. The device profile has carried `display.min` / `display.max` since it was written;
// nothing between the profile and the screen did anything with them.
//
// A SCALE, NOT AN OFFSET. Bipolar parameters happen to be a pure offset, but the pair (wire range,
// display range) also covers a parameter stored 0..127 that reads 0..100, or 5..300 BPM read as
// itself. One linear map handles all of them and needs no per-parameter code.
//
// THE INVERSE IS NOT OPTIONAL, and it is the half that is easy to forget. If a readout says -3 and
// typing -3 sets 61 on the wire, the two directions agree. If typing -3 sets -3, the control jumps
// somewhere nobody asked for the moment anyone edits by keyboard. Both directions live here so they
// cannot drift apart.
//
// ABSENT BY DEFAULT. No displayMin/displayMax means no scale, which means every existing control
// formats exactly as it did — this cannot change a panel that never opted in.
//
// AND `null` IS ABSENT. This is not a nicety, it is the whole correctness of the paragraph above.
// Both writers store a cleared bound as literal `null` — parameterAdoptionRules on every ordinary
// parameter it adopts, and the slider's "Remap readout" toggle when you turn it off. `Number(null)`
// is a finite `0`, so a naive coercion accepts that as a real bound and builds displayMin=0,
// displayMax=0: a scale that maps EVERY wire value to 0. The readout then reads 0.00 at every
// position and typing a number into it sets the wire minimum, silently, with the editor's own
// toggle still showing "Off". 591 controls on the committed QA-06 sheet were in that state.

import { numberOr } from './primitives.js';
// A cycle (parameterDisplay reads this file's scale), used only when a value is written, never as
// either module loads.
import { formatBehaviorDisplay } from './parameterDisplay.js';

/**
 * A display bound, or NaN for "there isn't one".
 *
 * Deliberately stricter than Number(). Every JavaScript coercion that turns a non-number into 0 is
 * a way for this scale to silently become the constant-zero map: `null` (a cleared bound), `''` (an
 * emptied number field), `[]`, `false`. A bound is a number, or a string holding one because it came
 * back through JSON or out of a hand-edited .conspire. Nothing else.
 */
function bound(value) {
  if (typeof value === 'number') return Number.isFinite(value) ? value : NaN;
  if (typeof value === 'string' && value.trim() !== '') {
    const parsed = Number(value);
    return Number.isFinite(parsed) ? parsed : NaN;
  }
  return NaN;
}

/**
 * The display scale on a Behavior or a ValueChannel's `format`, or null.
 *
 * Null in every ambiguous case: a missing bound, a non-finite one, a zero-width wire range (nothing
 * to map from), or a display range identical to the wire range (a map that would be the identity,
 * and carrying one costs a multiply and a rounding for no reason).
 */
export function displayScale(spec, wireMin, wireMax) {
  if (!spec) return null;
  const displayMin = bound(spec.displayMin);
  const displayMax = bound(spec.displayMax);
  if (!Number.isFinite(displayMin) || !Number.isFinite(displayMax)) return null;

  const min = numberOr(wireMin, 0);
  const max = numberOr(wireMax, 0);
  if (max === min) return null;
  if (displayMin === min && displayMax === max) return null;

  return { min, max, displayMin, displayMax };
}

/** Wire value -> the number to show. Outside the wire range it keeps extrapolating, deliberately:
 *  clamping here would hide a value that is out of range instead of showing that it is. */
export function toDisplay(scale, value) {
  if (!scale) return value;
  const n = numberOr(value, scale.min);
  return scale.displayMin + ((n - scale.min) / (scale.max - scale.min)) * (scale.displayMax - scale.displayMin);
}

/** The number a person typed -> the wire value. The exact inverse of toDisplay. */
export function fromDisplay(scale, value) {
  if (!scale) return value;
  const n = numberOr(value, scale.displayMin);
  if (scale.displayMax === scale.displayMin) return scale.min;
  return scale.min + ((n - scale.displayMin) / (scale.displayMax - scale.displayMin)) * (scale.max - scale.min);
}

/**
 * A value channel's value, as text for a person.
 *
 * Lives here rather than beside createValueChannel because the scale and the formatting cannot be
 * separated: precision depends on the scale (see displayPrecision), so splitting them across two
 * files would mean one of them guessing.
 *
 * Non-numeric channels — enum, array, anything that does not parse — are returned as they are.
 * Formatting an array as a number produced "NaN" on every arpeggiator, which is a good deal worse
 * than the raw text this replaced.
 */
export function formatChannelValue(channel, raw) {
  if (raw == null) return '';
  const type = String(channel?.type ?? '').trim().toLowerCase();
  if (type === 'enum' || type === 'array' || type === 'string' || Array.isArray(raw)) return String(raw);
  const numeric = Number(raw);
  if (!Number.isFinite(numeric)) return String(raw);

  const format = channel?.format ?? {};
  // Written as the synth writes it (a knob's display format, carried to its channel: valueControlLayers'
  // knobChannelFormat), as the knob's readout wrote it; the author's prefix and suffix round it.
  if (format.display && typeof format.display === 'object') {
    const described = formatBehaviorDisplay(format.display, channel?.min, channel?.max, numeric);
    if (described !== null) return `${String(format.prefix ?? '')}${described}${String(format.suffix ?? '')}`.trim();
  }
  const scale = displayScale(format, channel?.min, channel?.max);
  const shown = toDisplay(scale, numeric);
  const base = Number.isFinite(Number(format.precision))
    ? Math.max(0, Math.min(6, Math.round(Number(format.precision))))
    : (type === 'int' || type === 'bool' ? 0 : 2);
  const precision = displayPrecision(scale, base);

  const prefix = String(format.prefix ?? '');
  const suffix = String(format.suffix ?? '');
  const unit = String(format.unit ?? '');
  // Fixed point, no grouping — the same reason as formatSliderNumericValue: a channel readout is a
  // number a person types back, and toLocaleString on a comma-decimal locale made the two directions
  // disagree by a factor of a thousand.
  const text = shown.toFixed(precision);
  // A plus on a positive value, as formatSliderNumericValue writes it for a knob that asks for one.
  const sign = format.showSign === true && shown > 0 ? '+' : '';
  return `${prefix}${sign}${text}${suffix}${unit ? ` ${unit}` : ''}`.trim();
}

/**
 * How many decimals a display value needs so one wire step is still visible.
 *
 * A wire range of 61..67 shown as -3..+3 moves one-for-one and wants none. A range of 0..127 shown
 * as 0..100 moves 0.79 per step, and rounding that to a whole number makes two adjacent wire values
 * read the same — which looks exactly like a control that has stopped responding.
 */
export function displayPrecision(scale, fallback = 0) {
  if (!scale) return fallback;
  const perStep = Math.abs((scale.displayMax - scale.displayMin) / (scale.max - scale.min));
  if (perStep >= 1) return fallback;
  if (perStep >= 0.1) return Math.max(fallback, 1);
  return Math.max(fallback, 2);
}
