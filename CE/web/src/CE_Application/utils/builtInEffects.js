/**
 * HoSTage's own effects as the page knows them: what each setting runs from and to, for the
 * pictures in the Chain dock and for the browser preview. The sound is made in
 * CE/hostage/src/BuiltInEffects.cpp, whose table this repeats: change both.
 */
const linear = (id, name, group, low, high, normal, unit) => ({ id, name, group, scale: 'linear', low, high, normal, unit });
const log = (id, name, group, low, high, normal, unit, off = '') => ({ id, name, group, scale: 'log', low, high, normal, unit, off });
const choice = (id, name, group, choices, normal) => ({ id, name, group, scale: 'choice', choices, normal, low: 0, high: choices.length - 1, unit: '' });

export const BUILT_IN_EFFECTS = {
  'hostage.builtin.reverb': { name: 'Reverb', category: 'Fx|Reverb', picture: 'reverb', mix: 0.25, settings: [
    linear('size', 'Size', 'Space', 20, 150, 90, '%'),
    log('decay', 'Decay', 'Space', 0.2, 20, 2.2, 's'),
    linear('predelay', 'Pre-delay', 'Space', 0, 200, 12, 'ms'),
    log('damping', 'Damping', 'Tone', 1000, 20000, 6500, 'Hz'),
    log('lowcut', 'Low cut', 'Tone', 20, 600, 120, 'Hz', 'low'),
    linear('movement', 'Movement', 'Tone', 0, 100, 30, '%'),
    linear('width', 'Width', 'Tone', 0, 100, 100, '%'),
  ] },
  'hostage.builtin.delay': { name: 'Delay', category: 'Fx|Delay', picture: 'delay', mix: 0.3, settings: [
    choice('sync', 'Follow tempo', 'Time', ['Off', 'On'], 1),
    choice('note', 'Note', 'Time', ['1/16', '1/8 triplet', '1/8', '1/8 dotted', '1/4 triplet', '1/4', '1/4 dotted', '1/2'], 3),
    log('time', 'Time', 'Time', 10, 2000, 350, 'ms'),
    linear('feedback', 'Feedback', 'Echoes', 0, 95, 35, '%'),
    choice('pingpong', 'Side to side', 'Echoes', ['Off', 'On'], 0),
    log('lowcut', 'Low cut', 'Tone', 20, 1000, 120, 'Hz', 'low'),
    log('highcut', 'High cut', 'Tone', 1000, 20000, 6000, 'Hz', 'high'),
    linear('wobble', 'Wobble', 'Tone', 0, 100, 0, '%'),
  ] },
  'hostage.builtin.compressor': { name: 'Compressor', category: 'Fx|Dynamics', picture: 'compressor', mix: 1, settings: [
    linear('threshold', 'Threshold', 'Amount', -60, 0, -20, 'dB'),
    log('ratio', 'Ratio', 'Amount', 1, 20, 4, ':1'),
    linear('knee', 'Soft knee', 'Amount', 0, 24, 6, 'dB'),
    log('attack', 'Attack', 'Speed', 0.1, 200, 10, 'ms'),
    log('release', 'Release', 'Speed', 10, 2000, 150, 'ms'),
    log('lows', 'Ignore below', 'Speed', 20, 500, 20, 'Hz', 'low'),
    linear('makeup', 'Make-up', 'Amount', 0, 24, 0, 'dB'),
  ] },
  'hostage.builtin.eq': { name: 'EQ', category: 'Fx|EQ', picture: 'eq', mix: 1, settings: [
    log('lowcut', 'Low cut', 'Low', 20, 1000, 20, 'Hz', 'low'),
    log('lowhz', 'Low at', 'Low', 30, 500, 100, 'Hz'),
    linear('lowdb', 'Low', 'Low', -18, 18, 0, 'dB'),
    log('mid1hz', 'Mid 1 at', 'Mid 1', 60, 8000, 400, 'Hz'),
    linear('mid1db', 'Mid 1', 'Mid 1', -18, 18, 0, 'dB'),
    log('mid1q', 'Mid 1 focus', 'Mid 1', 0.3, 8, 1, ''),
    log('mid2hz', 'Mid 2 at', 'Mid 2', 200, 16000, 2500, 'Hz'),
    linear('mid2db', 'Mid 2', 'Mid 2', -18, 18, 0, 'dB'),
    log('mid2q', 'Mid 2 focus', 'Mid 2', 0.3, 8, 1, ''),
    log('highhz', 'High at', 'High', 1500, 16000, 8000, 'Hz'),
    linear('highdb', 'High', 'High', -18, 18, 0, 'dB'),
    log('highcut', 'High cut', 'High', 1000, 20000, 20000, 'Hz', 'high'),
    linear('output', 'Output', 'High', -18, 18, 0, 'dB'),
  ] },
};

/** A setting in its own unit, from the 0..1 the host speaks. */
export function realValue(setting, value) {
  if (setting.scale === 'log') return setting.low * (setting.high / setting.low) ** value;
  if (setting.scale === 'choice') return Math.round(value * setting.high);
  return setting.low + (setting.high - setting.low) * value;
}
export function normalisedValue(setting, real) {
  if (setting.scale === 'log') return Math.log(real / setting.low) / Math.log(setting.high / setting.low);
  return (real - setting.low) / (setting.high - setting.low);
}

/** Every setting's real value by id, for a picture. A cut that is off reads as null. */
export function realValues(ceId, parameters) {
  const out = {};
  for (const setting of BUILT_IN_EFFECTS[ceId]?.settings ?? []) {
    const value = parameters.find((p) => p.id === setting.id)?.value ?? normalisedValue(setting, setting.normal);
    out[setting.id] = (setting.off === 'low' && value <= 0) || (setting.off === 'high' && value >= 1) ? null : realValue(setting, value);
  }
  return out;
}

// --- the pictures ---------------------------------------------------------------------------------

/** What a bell and a shelf do at one frequency, in dB: the same second-order filters as the sound,
    on the analogue side, which is where they agree at any sample rate. */
export function bellDb(hz, f, gain, q) {
  const a = 10 ** (gain / 40), w = hz / f, side = (1 - w * w) ** 2;
  return 10 * Math.log10((side + (a * w / q) ** 2) / (side + (w / (a * q)) ** 2));
}
export function shelfDb(hz, f, gain, q, high) {
  const a = 10 ** (gain / 40), w = high ? f / hz : hz / f, slope = (a * w * w) / (q * q);
  return 20 * Math.log10(a) + 10 * Math.log10(((a - w * w) ** 2 + slope) / ((1 - a * w * w) ** 2 + slope));
}

/** What the EQ does at one frequency, in dB. */
export function eqDb(v, hz) {
  const s = (f) => hz / f;
  let db = v.output;
  if (v.lowcut !== null) db -= 10 * Math.log10(1 + s(v.lowcut) ** -4);
  if (v.highcut !== null) db -= 10 * Math.log10(1 + s(v.highcut) ** 4);
  return db + shelfDb(hz, v.lowhz, v.lowdb, 0.707, false) + bellDb(hz, v.mid1hz, v.mid1db, v.mid1q)
    + bellDb(hz, v.mid2hz, v.mid2db, v.mid2q) + shelfDb(hz, v.highhz, v.highdb, 0.707, true);
}

/** How loud the compressor lets a level through, both in dB. */
export function compressedDb(v, level) {
  const over = level - v.threshold, slope = 1 - 1 / v.ratio;
  const down = 2 * over >= v.knee ? slope * over
    : 2 * over > -v.knee ? (slope * (over + v.knee / 2) ** 2) / (2 * v.knee) : 0;
  return level - down + v.makeup;
}

const NOTE_BEATS = [1 / 4, 1 / 3, 1 / 2, 3 / 4, 2 / 3, 1, 3 / 2, 2];
export const delaySeconds = (v, tempo) => (v.sync ? NOTE_BEATS[v.note] * 60 / Math.max(20, tempo) : v.time / 1000);

/** The echoes that can still be heard: when, how loud (0..1) and on which side. */
export function delayEchoes(v, tempo) {
  const step = delaySeconds(v, tempo), out = [];
  for (let i = 0, level = 1; i < 40 && level > 0.03; i += 1, level *= v.feedback / 100)
    out.push({ at: step * (i + 1), level, side: v.pingpong ? (i % 2 ? 'right' : 'left') : 'both' });
  return out;
}

// --- the browser preview ----------------------------------------------------------------------------

/** What the host would print for this value (Setting::textOf in BuiltInEffects.cpp). */
export function builtInText(ceId, id, value) {
  const setting = BUILT_IN_EFFECTS[ceId]?.settings.find((s) => s.id === id);
  if (!setting) return null;
  const real = realValue(setting, value);
  if (setting.scale === 'choice') return setting.choices[real];
  if ((setting.off === 'low' && value <= 0) || (setting.off === 'high' && value >= 1)) return 'Off';
  const near = Math.abs(real) < 0.05 ? 0 : real;
  switch (setting.unit) {
    case 'Hz': return real >= 9950 ? `${(real / 1000).toFixed(1)} kHz` : real >= 999.5 ? `${(real / 1000).toFixed(2)} kHz` : `${real.toFixed(0)} Hz`;
    case 'ms': return `${real.toFixed(real < 9.95 ? 1 : 0)} ms`;
    case 's': return `${real.toFixed(1)} s`;
    case 'dB': return `${setting.low < 0 && setting.high > 0 && near >= 0 ? '+' : ''}${near.toFixed(1)} dB`;
    case '%': return `${real.toFixed(0)} %`;
    case ':1': return `${real.toFixed(1)} : 1`;
    default: return real.toFixed(2);
  }
}

/** The settings as the host would list them. */
export function builtInParameters(ceId) {
  return (BUILT_IN_EFFECTS[ceId]?.settings ?? []).map((s, index) => {
    const value = normalisedValue(s, s.normal), steps = s.choices?.length ?? 0;
    return { id: s.id, index, name: s.name, group: s.group, value, text: builtInText(ceId, s.id, value), defaultValue: value,
             numSteps: steps, discrete: steps > 0, boolean: s.choices?.[0] === 'Off', valueTexts: s.choices ?? [] };
  });
}
