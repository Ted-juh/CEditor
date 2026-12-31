// The CTRL49's page for each of HoSTage's own effects, as the host sends it: Ctrl49EffectPage.cpp
// in JavaScript, so the screen preview draws what the keyboard would be sent. Change both.

import { builtInText, compressedDb, delayEchoes, delaySeconds, eqDb, realValues } from '../utils/builtInEffects.js';

const text = (value) => {
  const bytes = [...new TextEncoder().encode(String(value))].slice(0, 90);
  return [bytes.length, ...bytes.map((b) => (b < 0x80 ? b : 0x3f))];
};
const clamp = (value, low, high) => Math.max(low, Math.min(high, value));
const place = (value, low, high) => Math.round(clamp((value - low) / (high - low), 0, 1) * 250);
const brief = (value) => value.replace(' triplet', ' T').replace(' dotted', ' D').replace(' : ', ':');

const MIX = ['@mix', 'Mix'];
export const EFFECT_PAGES = {
  'hostage.builtin.reverb': { title: 'REVERB', pads: [], pages: [[['size', 'Size'], ['decay', 'Decay'], ['predelay', 'Pre-dly'],
    ['damping', 'Damping'], ['lowcut', 'Low cut'], ['movement', 'Movement'], ['width', 'Width'], MIX]] },
  'hostage.builtin.delay': { title: 'DELAY', pads: [['sync', 'Tempo'], ['pingpong', 'Sides']], pages: [[['note', 'Note'],
    ['feedback', 'Feedback'], ['lowcut', 'Low cut'], ['highcut', 'High cut'], ['wobble', 'Wobble'], null, null, MIX]] },
  'hostage.builtin.compressor': { title: 'COMPRESSOR', pads: [], pages: [[['threshold', 'Thresh'], ['ratio', 'Ratio'], ['knee', 'Knee'],
    ['attack', 'Attack'], ['release', 'Release'], ['lows', 'Ignore <'], ['makeup', 'Make-up'], MIX]] },
  'hostage.builtin.eq': { title: 'EQ', pads: [], pages: [
    [['lowhz', 'Low at'], ['lowdb', 'Low'], ['mid1hz', 'Mid 1 at'], ['mid1db', 'Mid 1'], ['mid2hz', 'Mid 2 at'], ['mid2db', 'Mid 2'],
      ['highhz', 'High at'], ['highdb', 'High']],
    [['lowcut', 'Low cut'], ['mid1q', 'Mid 1 foc'], ['mid2q', 'Mid 2 foc'], ['highcut', 'High cut'], ['output', 'Output'], null, null, MIX]] },
};

const CURVE = Array.from({ length: 111 }, (_, i) => i / 110);

function timeMarks(span) {
  const step = [0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10].find((s) => span / s <= 5) ?? 20, down = [];
  for (let i = 1; step * i < span; i += 1)
    down.push([place(step * i, 0, span), step * i < 0.999 ? `${Math.round(step * i * 1000)} ms` : `${Math.round(step * i * 100) / 100} s`]);
  return { across: [[188, 'L'], [62, 'R']], down };
}

const PICTURES = {
  'hostage.builtin.eq'(v) {
    const x = (hz) => place(Math.log(hz), Math.log(20), Math.log(20000)), y = (db) => place(db, -24, 24);
    return { across: [[y(12), '+12'], [y(0), '0'], [y(-12), '-12']], down: [[x(100), '100'], [x(1000), '1k'], [x(10000), '10k']],
             curve: CURVE.map((at) => y(eqDb(v, 20 * 1000 ** at))),
             dots: [['lowhz', 'lowdb'], ['mid1hz', 'mid1db'], ['mid2hz', 'mid2db'], ['highhz', 'highdb']]
               .filter(([, gain]) => Math.abs(v[gain]) > 0.05).map(([hz]) => [x(v[hz]), y(eqDb(v, v[hz]))]) };
  },
  'hostage.builtin.compressor'(v) {
    const x = (db) => place(db, -60, 0), y = (db) => place(db, -60, 12);
    return { across: [[y(0), '0'], [y(-20), '-20'], [y(-40), '-40']], down: [[x(-40), '-40'], [x(-20), '-20'], [x(0), '0 dB in']],
             limit: x(v.threshold), curve: CURVE.map((at) => y(compressedDb(v, -60 + 60 * at))) };
  },
  'hostage.builtin.delay'(v, tempo) {
    const echoes = delayEchoes(v, tempo), span = delaySeconds(v, tempo) * Math.max(2, echoes.length) * 1.06;
    return { ...timeMarks(span), bars: echoes.map((e) => {
      const reach = Math.round(118 * e.level);
      return [place(e.at, 0, span), e.side === 'right' ? 125 : 125 + reach, e.side === 'left' ? 125 : 125 - reach];
    }) };
  },
  'hostage.builtin.reverb'(v) {
    const wait = v.predelay / 1000, span = (wait + v.decay) * 1.04, highs = clamp(v.damping / 20000, 0.12, 1) ** 0.6;
    return { ...timeMarks(span), tail: [place(wait, 0, span), place(wait + v.decay, 0, span), place(wait + v.decay * highs, 0, span)] };
  },
};

/** buildEffectPayload in Ctrl49EffectPage.cpp. `parameters` are { id, value } as the host lists them. */
export function effectPayload(ceId, parameters, { page = 0, mix = 1, on = true, tempo = 120, right = '', following = false } = {}) {
  const about = EFFECT_PAGES[ceId], values = realValues(ceId, parameters);
  const at = (id) => parameters.find((p) => p.id === id).value;
  const out = text(about.title), positions = [];
  for (const knob of about.pages[clamp(page, 0, about.pages.length - 1)]) {
    const [id, label] = knob?.[0] === 'note' && !values.sync ? ['time', 'Time'] : knob ?? [];
    const position = !id ? 0 : id === '@mix' ? mix : at(id);
    out.push(...text(!id ? '' : `${label}|${id === '@mix' ? `${Math.round(mix * 100)}%` : brief(builtInText(ceId, id, position))}`));
    positions.push(Math.round(position * 127));
  }
  const pads = [['On', on], ...about.pads.map(([id, name]) => [name, values[id] > 0.5])];
  if (following) {
    while (pads.length < 6) pads.push(['', false]);
    pads.push(['Unfollow', false]);
  }
  const { across, down, limit = 255, curve = [], dots = [], bars = [], tail = [0, 0, 0] } = PICTURES[ceId](values, tempo);
  const marks = (list) => [list.length, ...list.flatMap(([where, name]) => [where, ...text(name)])];
  return [...out, ...positions, ...text(right), on ? 1 : 0, pads.length, ...pads.flatMap(([name, lit]) => [...text(name), lit ? 1 : 0]),
          ...marks(across), ...marks(down), limit, curve.length, ...curve, dots.length, ...dots.flat(), bars.length, ...bars.flat(), ...tail];
}

/** The pads of a set_effect payload, for the buttons beside the app's own screen. */
export function readEffectPads(bytes) {
  let i = 0;
  const word = () => { const n = bytes[i] ?? 0; i += 1 + n; return String.fromCharCode(...bytes.slice(i - n, i)); };
  for (let n = 0; n < 9; n += 1) word();
  i += 8;
  word();
  i += 1;
  return Array.from({ length: bytes[i++] ?? 0 }, () => ({ name: word(), on: bytes[i++] === 1, hint: false }));
}
