// Curve Display — pure math for a drawn frequency response: the curve a filter of a given type,
// slope, cutoff and resonance has, the dot that sits on it, and what a drag of that dot means.
// No DOM/store deps — shared by the renderer (draw), the preview surface (follow + drag) and the
// script verbs, and unit-tested.
//
// WHAT THE CURVE IS, AND IS NOT. It is the response of a textbook filter: a second-order section
// for 12 dB, and for 24 dB that section in series with a flat (Butterworth) one. It is not a model
// of any instrument's filter, and no device profile says where a cutoff of 64 sits in hertz
// (every cutoff in the library is a raw range with no unit). So the frequency axis is the
// component's own Lowest and Highest, and a readout in hertz is as right as those two are.

function num(value, fallback = 0) {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
}
function clamp(n, lo, hi) { return n < lo ? lo : n > hi ? hi : n; }
function clamp01(n) { return clamp(n, 0, 1); }

/** The filter types the display draws. The editor's picker and the script verb both read this. */
export const CURVE_FILTER_TYPES = ['lowpass', 'highpass', 'bandpass', 'notch'];
/** The slopes, in dB per octave, as the picker and the verb spell them. */
export const CURVE_SLOPES = ['12', '24'];

const FLAT_Q = Math.SQRT1_2;
/** How far below 0 dB the plot reaches. */
export const CURVE_FLOOR_DB = -42;
/** Headroom above the tallest resonance peak. */
const CURVE_HEADROOM_DB = 6;

export function curveConfig(control) {
  return control?._children?.Curve ?? {};
}

export function curveFilterType(value) {
  const type = String(value ?? '').trim().toLowerCase();
  return CURVE_FILTER_TYPES.includes(type) ? type : 'lowpass';
}
export function curveSlope(value) {
  return Number(value) === 12 ? 12 : 24;
}

/** The frequency axis: lowest and highest in hertz, kept apart and above zero. */
export function curveRange(cfg) {
  const low = clamp(num(cfg?.lowestHz, 20), 1, 100000);
  const high = clamp(num(cfg?.highestHz, 20000), low * 2, 200000);
  return { low, high };
}
/** The tallest a resonance peak is drawn, in dB. */
export function curvePeakDb(cfg) {
  return clamp(num(cfg?.resonanceDb, 18), 0, 48);
}
/** What it draws: one filter, an equaliser's bands added together, or an oscillator's waveform. */
export const CURVE_MODES = ['filter', 'eq', 'wave'];
export function curveMode(cfg) {
  const mode = String(cfg?.mode ?? '').trim().toLowerCase();
  return CURVE_MODES.includes(mode) ? mode : 'filter';
}
/** How far an equaliser band boosts or cuts at the top and bottom of its gain, in dB. */
export function curveGainDb(cfg) {
  return clamp(num(cfg?.gainDb, 18), 1, 48);
}
/** The plot's vertical range in dB: a filter's falls away below 0, an equaliser's is even about it. */
export function curveDbRange(cfg) {
  if (curveMode(cfg) === 'eq') {
    const reach = curveGainDb(cfg) + CURVE_HEADROOM_DB;
    return { top: reach, bottom: -reach };
  }
  return { top: curvePeakDb(cfg) + CURVE_HEADROOM_DB, bottom: CURVE_FLOOR_DB };
}

/** The resting position from config: cutoff and resonance, each 0..1. */
export function curvePos(control) {
  const cfg = curveConfig(control);
  return { cutoff: clamp01(num(cfg.cutoff, 0.6)), resonance: clamp01(num(cfg.resonance, 0.3)) };
}

/** A cutoff position (0..1) as hertz: evenly spaced in octaves from lowest to highest. */
export function curveHz(cutoff, cfg) {
  const { low, high } = curveRange(cfg);
  return low * Math.pow(high / low, clamp01(num(cutoff, 0)));
}
/** …and back. */
export function curveCutoffFromHz(hz, cfg) {
  const { low, high } = curveRange(cfg);
  return clamp01(Math.log(clamp(num(hz, low), low, high) / low) / Math.log(high / low));
}

/** "880 Hz", "1.2 kHz": the readout. */
export function formatCurveHz(hz) {
  const n = num(hz, 0);
  if (n >= 10000) return `${(n / 1000).toFixed(1)} kHz`;
  if (n >= 1000) return `${(n / 1000).toFixed(2)} kHz`;
  return `${Math.round(n)} Hz`;
}

// The resonant section's Q for a resonance of 0..1: flat at 0, and at 1 a peak `peakDb` taller.
function curveQ(resonance, peakDb) {
  return FLAT_Q * Math.pow(10, (clamp01(num(resonance, 0)) * peakDb) / 20);
}

// One second-order section's gain at w = f / cutoff.
function sectionGain(type, w, q) {
  const w2 = w * w;
  const den = Math.sqrt((1 - w2) * (1 - w2) + (w / q) * (w / q));
  if (den === 0) return type === 'notch' ? 0 : 1e6;
  if (type === 'highpass') return w2 / den;
  // Constant skirt: more resonance raises the peak and leaves the slopes where they were, which
  // is what a resonant band-pass does on an instrument. The flat one peaks at 0 dB.
  if (type === 'bandpass') return (w / FLAT_Q) / den;
  if (type === 'notch') return Math.abs(1 - w2) / den;
  return 1 / den;
}

/** The response in dB at one frequency, for a filter described as { filterType, slope, cutoff, resonance }. */
export function curveDbAt(hz, filter, cfg) {
  const type = curveFilterType(filter?.filterType);
  const w = num(hz, 1) / curveHz(filter?.cutoff, cfg);
  let gain = sectionGain(type, w, curveQ(filter?.resonance, curvePeakDb(cfg)));
  if (curveSlope(filter?.slope) === 24) gain *= sectionGain(type, w, FLAT_Q);
  return gain <= 0 ? -200 : 20 * Math.log10(gain);
}

// What the curve reads at its own cutoff with no resonance; every dB of resonance adds to this.
function curveBaseDb(filter) {
  const type = curveFilterType(filter?.filterType);
  if (type === 'bandpass' || type === 'notch') return 0;
  return curveSlope(filter?.slope) === 24 ? -6.0206 : -3.0103;
}
/**
 * Where the dot sits, in dB. On the curve at the cutoff for low-, high- and band-pass. A notch has
 * no height there (that is the notch), so its dot rides above it and still says how sharp it is.
 */
export function curveDotDb(filter, cfg) {
  return curveBaseDb(filter) + clamp01(num(filter?.resonance, 0)) * curvePeakDb(cfg);
}

/** Inner plot rect (px) inside the control, honouring padding. */
export function curveGeometry(width, height, pad = 8) {
  const p = Math.max(0, num(pad, 8));
  return { x0: p, y0: p, w: Math.max(1, num(width, 0) - p * 2), h: Math.max(1, num(height, 0) - p * 2) };
}
export function curveXForHz(hz, geom, cfg) {
  const { low, high } = curveRange(cfg);
  return geom.x0 + (Math.log(clamp(num(hz, low), low, high) / low) / Math.log(high / low)) * geom.w;
}
export function curveYForDb(db, geom, cfg) {
  const { top, bottom } = curveDbRange(cfg);
  return geom.y0 + ((top - clamp(num(db, 0), bottom, top)) / (top - bottom)) * geom.h;
}

/** The curve as plot points, one every `stepPx` pixels and one exactly at the cutoff. */
export function curvePoints(filter, geom, cfg, stepPx = 2) {
  const { low, high } = curveRange(cfg);
  const count = Math.max(2, Math.ceil(geom.w / Math.max(0.5, stepPx)) + 1);
  const at = [];
  for (let i = 0; i < count; i += 1) at.push(i / (count - 1));
  // The peak (or the notch) is narrower than a step when the resonance is high: without a sample
  // on it the drawn peak would flicker in height as the cutoff moves.
  at.push(clamp01(num(filter?.cutoff, 0)));
  at.sort((a, b) => a - b);
  return at.map((t) => {
    const hz = low * Math.pow(high / low, t);
    return { x: geom.x0 + t * geom.w, y: curveYForDb(curveDbAt(hz, filter, cfg), geom, cfg) };
  });
}

/** The dot's pixel position. */
export function curveDotPx(filter, geom, cfg) {
  return {
    px: geom.x0 + clamp01(num(filter?.cutoff, 0)) * geom.w,
    py: curveYForDb(curveDotDb(filter, cfg), geom, cfg),
  };
}

/**
 * A drag of the dot: sideways is cutoff across the whole plot, up is resonance at the plot's own
 * dB scale, so the dot stays under the pointer. `fine` is a tenth of that.
 */
export function curveDrag(start, dxPx, dyPx, geom, cfg, fine = false) {
  const { top, bottom } = curveDbRange(cfg);
  const scale = fine ? 0.1 : 1;
  const peak = curvePeakDb(cfg);
  const dbPerPx = (top - bottom) / geom.h;
  return {
    cutoff: clamp01(num(start?.cutoff, 0) + (num(dxPx, 0) / geom.w) * scale),
    resonance: peak <= 0 ? clamp01(num(start?.resonance, 0))
      : clamp01(num(start?.resonance, 0) - ((num(dyPx, 0) * dbPerPx) / peak) * scale),
  };
}

/** The vertical grid: the decades inside the range, as { hz, label }. */
export function curveGridHz(cfg) {
  const { low, high } = curveRange(cfg);
  const lines = [];
  for (let hz = Math.pow(10, Math.ceil(Math.log10(low) - 1e-9)); hz < high * (1 - 1e-9); hz *= 10) {
    if (hz > low * (1 + 1e-9)) lines.push({ hz, label: hz >= 1000 ? `${hz / 1000}k` : String(hz) });
  }
  return lines;
}
/** The horizontal grid: every 12 dB inside the plot. */
export function curveGridDb(cfg) {
  const { top, bottom } = curveDbRange(cfg);
  const lines = [];
  for (let db = Math.floor(top / 12) * 12; db > bottom; db -= 12) lines.push(db);
  return lines;
}

/**
 * The type and slope a selector's choice names, read from its label: "LP 24", "High Pass",
 * "BPF", "Notch 12 dB". Either half is null when the label does not say, and the display then
 * keeps its own.
 */
export function curveTypeFromText(text) {
  const s = String(text ?? '').toLowerCase();
  let filterType = null;
  if (/notch|reject|\bbr\b|\bbrf\b|band[\s-]*stop/.test(s)) filterType = 'notch';
  else if (/high|\bhp\b|\bhpf\b|\bhp\d/.test(s)) filterType = 'highpass';
  else if (/band|\bbp\b|\bbpf\b|\bbp\d/.test(s)) filterType = 'bandpass';
  else if (/low|\blp\b|\blpf\b|\blp\d/.test(s)) filterType = 'lowpass';
  let slope = null;
  if (/24|4[\s-]*pole|\b4p\b/.test(s)) slope = 24;
  else if (/12|2[\s-]*pole|\b2p\b/.test(s)) slope = 12;
  return { filterType, slope };
}

/** A source's value inside its range, as 0..1. */
export function curveNormal(range) {
  if (!range) return null;
  const span = num(range.max, 0) - num(range.min, 0);
  return span === 0 ? 0 : clamp01((num(range.value, 0) - num(range.min, 0)) / span);
}

/**
 * The filter the display draws: its own settings, with whatever its sources say laid over them.
 * `live` is { cutoff, resonance, typeText }, each undefined where there is no source.
 */
export function curveFilter(cfg, live = {}) {
  const named = live.typeText === undefined ? {} : curveTypeFromText(live.typeText);
  return {
    filterType: named.filterType ?? curveFilterType(cfg?.filterType),
    slope: named.slope ?? curveSlope(cfg?.slope),
    cutoff: clamp01(num(live.cutoff ?? cfg?.cutoff, 0.6)),
    resonance: clamp01(num(live.resonance ?? cfg?.resonance, 0.3)),
  };
}

// --- Equaliser mode: several bands, each a shelf or a bell, added together ------------------

/** The kinds of band. The editor's picker and the script verb both read this. */
export const CURVE_BAND_KINDS = ['lowshelf', 'peak', 'highshelf'];
export function curveBandKind(value) {
  const kind = String(value ?? '').trim().toLowerCase();
  return CURVE_BAND_KINDS.includes(kind) ? kind : 'peak';
}

/**
 * The bands the display draws: its own, each as { id, kind, freq, gain, q } with the three
 * values 0..1, and whatever its sources say laid over them. `live` is a list beside the bands,
 * each entry { freq, gain, q } with a value only where that band has a source (or a drag).
 * A gain of 0.5 is flat.
 */
export function curveBands(cfg, live = []) {
  return (Array.isArray(cfg?.bands) ? cfg.bands : []).map((band, index) => {
    const over = live?.[index] ?? {};
    return {
      id: String(band?.id ?? index),
      kind: curveBandKind(band?.kind),
      freq: clamp01(num(over.freq ?? band?.freq, 0.5)),
      gain: clamp01(num(over.gain ?? band?.gain, 0.5)),
      q: clamp01(num(over.q ?? band?.q, 0.35)),
    };
  });
}
/** One band's boost or cut in dB. */
export function curveBandDb(band, cfg) {
  return (clamp01(num(band?.gain, 0.5)) * 2 - 1) * curveGainDb(cfg);
}
/** A bell's Q for a width of 0..1: 0 is broad (0.4), 1 is narrow (10). */
export function curveBandQ(band) {
  return 0.4 * Math.pow(25, clamp01(num(band?.q, 0.35)));
}
// One band's gain (as a ratio) at w = f / its own frequency. The analogue prototypes of the
// usual equaliser sections; a shelf's corner is fixed at the flat Q, so Width is a bell's only.
function bandGain(kind, w, db, q) {
  if (db === 0) return 1;
  const a = Math.pow(10, db / 40);
  const w2 = w * w;
  if (kind === 'peak') {
    const up = (1 - w2) * (1 - w2), across = w * w;
    return Math.sqrt((up + across * (a / q) * (a / q)) / (up + across / ((a * q) * (a * q))));
  }
  const mid = (Math.sqrt(a) * w / FLAT_Q) * (Math.sqrt(a) * w / FLAT_Q);
  const low = (a - w2) * (a - w2) + mid, high = (1 - a * w2) * (1 - a * w2) + mid;
  return kind === 'lowshelf' ? a * Math.sqrt(low / high) : a * Math.sqrt(high / low);
}
/** The equaliser's response in dB at one frequency: every band's, added. */
export function curveEqDbAt(hz, bands, cfg) {
  let db = 0;
  for (const band of bands ?? []) {
    const gain = bandGain(band.kind, num(hz, 1) / curveHz(band.freq, cfg), curveBandDb(band, cfg), curveBandQ(band));
    db += 20 * Math.log10(Math.max(gain, 1e-10));
  }
  return db;
}
/** The equaliser's curve as plot points, with one exactly at each band. */
export function curveEqPoints(bands, geom, cfg, stepPx = 2) {
  const { low, high } = curveRange(cfg);
  const count = Math.max(2, Math.ceil(geom.w / Math.max(0.5, stepPx)) + 1);
  const at = [];
  for (let i = 0; i < count; i += 1) at.push(i / (count - 1));
  for (const band of bands ?? []) at.push(band.freq);
  at.sort((a, b) => a - b);
  return at.map((t) => {
    const hz = low * Math.pow(high / low, t);
    return { x: geom.x0 + t * geom.w, y: curveYForDb(curveEqDbAt(hz, bands, cfg), geom, cfg) };
  });
}
// A bell reaches its gain at its own frequency; a shelf is half way there at its corner, and only
// arrives further out. So a shelf's dot, at its corner, sits at half its gain: on its own curve.
const bandDotShare = (kind) => (kind === 'peak' ? 1 : 0.5);
/** A band's dot: at its frequency, where its own curve is there, whatever its neighbours add. */
export function curveBandPx(band, geom, cfg) {
  return { px: geom.x0 + band.freq * geom.w, py: curveYForDb(curveBandDb(band, cfg) * bandDotShare(band?.kind), geom, cfg) };
}
/** The band whose dot is nearest a point and within `radius` of it, by its place in the list; or -1. */
export function curveBandAt(bands, geom, cfg, x, y, radius = 14) {
  let best = -1, bestAt = radius;
  (bands ?? []).forEach((band, index) => {
    const dot = curveBandPx(band, geom, cfg);
    const d = Math.hypot(dot.px - num(x, 0), dot.py - num(y, 0));
    if (d <= bestAt) { best = index; bestAt = d; }
  });
  return best;
}
/** A drag of a band's dot: sideways is its frequency, up and down its gain, the dot under the pointer. `start` is { kind, freq, gain }. */
export function curveBandDrag(start, dxPx, dyPx, geom, cfg, fine = false) {
  const { top, bottom } = curveDbRange(cfg);
  const scale = fine ? 0.1 : 1;
  const dbPerPx = (top - bottom) / geom.h;
  return {
    freq: clamp01(num(start?.freq, 0.5) + (num(dxPx, 0) / geom.w) * scale),
    // A shelf's dot is at half its gain, so its gain moves twice as far as the dot does.
    gain: clamp01(num(start?.gain, 0.5) - ((num(dyPx, 0) * dbPerPx) / (2 * curveGainDb(cfg) * bandDotShare(start?.kind))) * scale),
  };
}
/** "+6.0 dB", "-12.5 dB", "0.0 dB". */
export function formatCurveDb(db) {
  const n = Math.round(num(db, 0) * 10) / 10;
  return `${n > 0 ? '+' : ''}${n.toFixed(1)} dB`;
}

// --- Waveform mode: an oscillator's shape over a few cycles ----------------------------------

/** The shapes. The editor's picker and the script verb both read this. */
export const CURVE_WAVE_SHAPES = ['sine', 'triangle', 'saw', 'square', 'pulse', 'noise'];
export function curveWaveShape(value) {
  const shape = String(value ?? '').trim().toLowerCase();
  return CURVE_WAVE_SHAPES.includes(shape) ? shape : 'sine';
}
/** The shape a selector's choice names, read from its label: "Saw", "SQR", "Tri", "PWM"; or null. */
export function curveWaveFromText(text) {
  const s = String(text ?? '').toLowerCase();
  if (/noise|\bnoi\b|\brnd\b|random/.test(s)) return 'noise';
  if (/pulse|pwm|\bpw\b|\bpls\b/.test(s)) return 'pulse';
  if (/square|\bsqu?\b|\bsqr\b/.test(s)) return 'square';
  if (/saw|ramp/.test(s)) return 'saw';
  if (/tri/.test(s)) return 'triangle';
  if (/sine|\bsin\b/.test(s)) return 'sine';
  return null;
}
export function curveWaveCycles(cfg) {
  return clamp(Math.round(num(cfg?.waveCycles, 2)), 1, 8);
}
/**
 * The waveform the display draws: its own settings, with whatever its sources say laid over them.
 * `live` is { waveWidth, waveLevel, shapeText }, each undefined where there is no source.
 * Width is a pulse's duty (0.5 a square) and a triangle's lean (0.5 even, 1 a rising saw); the
 * other shapes have none.
 */
export function curveWave(cfg, live = {}) {
  const named = live.shapeText === undefined ? null : curveWaveFromText(live.shapeText);
  return {
    shape: named ?? curveWaveShape(cfg?.waveShape),
    width: clamp01(num(live.waveWidth ?? cfg?.waveWidth, 0.5)),
    level: clamp01(num(live.waveLevel ?? cfg?.waveLevel, 1)),
    cycles: curveWaveCycles(cfg),
  };
}
/** Whether a shape has a width to set. */
export function curveWaveHasWidth(shape) {
  return shape === 'pulse' || shape === 'triangle';
}
// A pulse never closes and a triangle never stands upright: there would be nothing left to draw.
const waveSpan = (width) => 0.05 + 0.9 * clamp01(num(width, 0.5));
// Noise, the same every time it is drawn: sixteen held values a cycle from a fixed sequence.
const NOISE_STEPS = 16;
function noiseValue(index) {
  const x = Math.sin((index + 1) * 12.9898) * 43758.5453;
  return (x - Math.floor(x)) * 2 - 1;
}
/** One cycle as corners, [phase 0..1, value -1..1], in the order they are drawn. */
export function curveWaveCycle(shape, width = 0.5, cycle = 0) {
  if (shape === 'triangle') { const p = waveSpan(width); return [[0, -1], [p, 1], [1, -1]]; }
  if (shape === 'saw') return [[0, -1], [1, 1], [1, -1]];
  if (shape === 'square' || shape === 'pulse') {
    const d = shape === 'square' ? 0.5 : waveSpan(width);
    return [[0, 1], [d, 1], [d, -1], [1, -1], [1, 1]];
  }
  if (shape === 'noise') {
    const out = [];
    for (let i = 0; i < NOISE_STEPS; i += 1) {
      const v = noiseValue(cycle * NOISE_STEPS + i);
      out.push([i / NOISE_STEPS, v], [(i + 1) / NOISE_STEPS, v]);
    }
    return out;
  }
  const out = [];
  for (let i = 0; i <= 48; i += 1) out.push([i / 48, Math.sin((i / 48) * Math.PI * 2)]);
  return out;
}
// The waveform fills nine tenths of the plot's height at full level.
const WAVE_REACH = 0.9;
export function curveWaveY(value, level, geom) {
  return geom.y0 + geom.h / 2 - clamp(num(value, 0), -1, 1) * clamp01(num(level, 1)) * (geom.h / 2) * WAVE_REACH;
}
/** The waveform as plot points, every cycle's corners in turn. */
export function curveWavePoints(wave, geom) {
  const points = [];
  const span = geom.w / wave.cycles;
  for (let c = 0; c < wave.cycles; c += 1) {
    for (const [phase, value] of curveWaveCycle(wave.shape, wave.width, c)) {
      points.push({ x: geom.x0 + (c + phase) * span, y: curveWaveY(value, wave.level, geom) });
    }
  }
  return points;
}
/** The dot: across the plot by width, at the height of the wave's top. */
export function curveWaveDotPx(wave, geom) {
  return { px: geom.x0 + wave.width * geom.w, py: curveWaveY(1, wave.level, geom) };
}
/** A drag of the dot: sideways is width, up and down level, the dot under the pointer. */
export function curveWaveDrag(start, dxPx, dyPx, geom, fine = false) {
  const scale = fine ? 0.1 : 1;
  return {
    waveWidth: clamp01(num(start?.waveWidth, 0.5) + (num(dxPx, 0) / geom.w) * scale),
    waveLevel: clamp01(num(start?.waveLevel, 1) - (num(dyPx, 0) / ((geom.h / 2) * WAVE_REACH)) * scale),
  };
}
/** "Sine", "Pulse 30%", "Triangle 50%": the readout. */
export function formatCurveWave(wave) {
  const name = wave.shape.charAt(0).toUpperCase() + wave.shape.slice(1);
  return curveWaveHasWidth(wave.shape) ? `${name} ${Math.round(waveSpan(wave.width) * 100)}%` : name;
}
