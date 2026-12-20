/**
 * pixelEffects.js — what plays in a Pixel Display's dots: its Screen effects (the Components
 * showcase's Pixel Display, phase 2: docs/design/component-presets.md, The Pixel Display).
 *
 * The LCD's effects (utils/lcdEffects.js) act on a grid of characters. A Pixel Display has no cells:
 * by the time it is drawn it is one frame of dots (editor/LcdGraphicCanvas.svelte composes it, a
 * palette index a dot), and each of its words is a bitmap of its own before it is stamped in. So
 * these act there, and every element of every kind gets them:
 *
 *   power     the panel opens: the backlight, then the rows; every dot lit a moment; a VFD warming;
 *             a tube's line opening out to the screen; a splash of words typed in and held
 *   change    an element's words change: only the characters that changed roll up a dot at a time,
 *             invert, are typed again, fade their old dots out, scramble, or dissolve
 *   page      its page changes: a wipe, a blank, a dissolve dot by dot, a pixelation coarse to fine,
 *             or its elements arriving one after another
 *   arrival   as a page shows, each element slides or drops in, one after another
 *   phosphor  a dot fades as it goes out (afterglow); a dot lit a long while stays faintly when it
 *             goes out (burn-in); a brighter band rolls down the glass (the renderer draws that one)
 *   backlight it dims for want of anything new, and flashes as a message comes up (the LCD's own)
 *
 * The rules (decided with the owner, the LCD's in dots): nothing leaves the screen, nothing takes a
 * colour the screen does not have, each plays once when something happens and settles quickly. A
 * character is found from the dots themselves: the columns where the old and the new words differ,
 * widened to the gaps either side, which is where one glyph ends and the next begins.
 *
 * Pure: a frame is a typed array a dot per entry, row by row; times are milliseconds. The canvas and
 * the renderer keep the clocks.
 */
import { scatteredRank } from './optionStagger.js';
import { QUIET_MS, idleDim, messageFlash, FLASH_MS } from './lcdEffects.js';
import { meterTestLevel } from './meterMotion.js';
import { FONT_ADVANCE, FONT_H, pixelTextOffsets, pixelTextWidth } from './pixelFont.js';

export { QUIET_MS, idleDim, messageFlash, FLASH_MS };

export const PIXEL_POWER_EFFECTS = Object.freeze(['off', 'fade', 'selftest', 'warmup', 'crt', 'splash']);
export const PIXEL_CHANGE_EFFECTS = Object.freeze(['off', 'roll', 'flash', 'type', 'ghost', 'decode', 'dissolve']);
export const PIXEL_PAGE_EFFECTS = Object.freeze(['off', 'wipe', 'blank', 'dissolve', 'pixelate', 'cascade']);
export const PIXEL_ENTRY_EFFECTS = Object.freeze(['off', 'slide', 'bounce']);
/** The page effects the canvas plays on the dots; a cascade is played by the renderer, on elements. */
export const DOT_PAGE_EFFECTS = Object.freeze(['wipe', 'blank', 'dissolve', 'pixelate']);
/** The stand-ins for a signal an element with nothing behind it plays in Preview: the Meter's own. */
export const PIXEL_TEST_SIGNALS = Object.freeze(['', 'program', 'sweep', 'bursts']);

export const PIXEL_POWER_LABELS = Object.freeze({ off: 'None', fade: 'Power on', selftest: 'Self-test', warmup: 'Warm up', crt: 'CRT on', splash: 'Boot splash' });
export const PIXEL_CHANGE_LABELS = Object.freeze({ off: 'None', roll: 'Roll', flash: 'Flash', type: 'Type over', ghost: 'Ghosting', decode: 'Decode', dissolve: 'Dissolve' });
export const PIXEL_PAGE_LABELS = Object.freeze({ off: 'None', wipe: 'Wipe', blank: 'Blank', dissolve: 'Dissolve', pixelate: 'Pixelate', cascade: 'Cascade' });
export const PIXEL_ENTRY_LABELS = Object.freeze({ off: 'None', slide: 'Slide in', bounce: 'Bounce in' });
export const PIXEL_TEST_SIGNAL_LABELS = Object.freeze({ '': 'None', program: 'Programme', sweep: 'Sweep', bursts: 'Bursts' });

/** How long each plays, in ms. A retype waits its turn along the changed run; a cascade's and an
 *  arrival's figures are a step between one element and the next. */
export const PIXEL_EFFECT_MS = Object.freeze({
  fade: 1130, selftest: 760, warmup: 1200, crt: 480,
  roll: 220, flash: 260, type: 45, ghost: 320, decode: 300, dissolve: 340,
  wipe: 300, blank: 160, pageDissolve: 360, pixelate: 440, cascade: 90,
  slide: 280, bounce: 520, entryStep: 70,
});

const FADE_LIGHT_MS = 450;
const FADE_BANDS = 8;
const FADE_BAND_MS = 70;
const SELFTEST_LIT_MS = 600;
const CRT_LINE_MS = 140;
const SPLASH_BLANK_MS = 220;
const SPLASH_TYPE_MS = 45;
const SPLASH_HOLD_MS = 900;
const SPLASH_CLEAR_MS = 120;
/** A dot lit this long leaves a mark when it goes out; the mark starts this bright and heals. */
export const BURN_AFTER_MS = 3000;
export const BURN_LEVEL = 0.22;
export const BURN_HEAL_MS = 15000;

const clamp01 = (n) => (n < 0 ? 0 : n > 1 ? 1 : n);
const num = (value, fallback) => {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
};
const ease = (p) => 1 - (1 - p) * (1 - p);
const easeOutCubic = (p) => 1 - (1 - p) ** 3;
function easeOutBounce(p) {
  const n = 7.5625;
  const d = 2.75;
  if (p < 1 / d) return n * p * p;
  if (p < 2 / d) { const q = p - 1.5 / d; return n * q * q + 0.75; }
  if (p < 2.5 / d) { const q = p - 2.25 / d; return n * q * q + 0.9375; }
  const q = p - 2.625 / d;
  return n * q * q + 0.984375;
}
/** A dot's share of a frame-seeded noise, 0 to 1: the same dot and step give the same answer. */
function noise(i, step) {
  let h = Math.imul(i + 1, 0x9e3779b1) ^ Math.imul(step + 7, 0x85ebca6b);
  h = Math.imul(h ^ (h >>> 13), 0xc2b2ae35);
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296;
}

/** A display's Screen effects as its settings give them, or null where none is set. */
export function pixelEffectsOf(pixel = {}) {
  const pick = (value, list) => (list.includes(String(value ?? 'off')) ? String(value ?? 'off') : 'off');
  const fx = {
    power: pick(pixel.powerOn, PIXEL_POWER_EFFECTS),
    change: pick(pixel.changeEffect, PIXEL_CHANGE_EFFECTS),
    page: pick(pixel.pageEffect, PIXEL_PAGE_EFFECTS),
    entry: pick(pixel.elementEntry, PIXEL_ENTRY_EFFECTS),
    idleDim: Math.max(0, Math.min(600, num(pixel.idleDim, 0))),
    idleLevel: clamp01(num(pixel.idleLevel, 30) / 100),
    messageFlash: pixel.messageFlash === true,
    splash: String(pixel.splashText ?? ''),
    afterglowMs: Math.max(0, Math.min(3000, Math.round(num(pixel.afterglowMs, 0)))),
    refreshRoll: pixel.refreshRoll === true,
    burnIn: pixel.burnIn === true,
  };
  const any = fx.power !== 'off' || fx.change !== 'off' || fx.page !== 'off' || fx.entry !== 'off' || fx.idleDim > 0
    || fx.messageFlash || fx.afterglowMs > 0 || fx.refreshRoll || fx.burnIn;
  return any ? fx : null;
}

// --- Power ------------------------------------------------------------------------------------

/**
 * A boot splash's words laid out on a `w` by `h` screen: its text, '|' between lines, each line
 * centred; READY when empty. In the built-in font, at the largest whole scale that fits them all.
 * On a display with a custom font, in that font at its own size: a custom font is there to be
 * finer than the built-in one, and doubling its dots would undo that. `lines` are for drawing (each
 * a text element), `glyphs` the boxes the typing reveals, in order.
 */
export function splashLayout(text, w, h, customFont = null) {
  const raw = String(text ?? '').split('|').map((line) => line.trim());
  const words = raw.some(Boolean) ? raw.filter((line, i) => line || i < raw.length - 1) : ['READY'];
  if (customFont?.src) {
    const glyphH = Math.max(2, Math.round(Number(customFont.glyphH) || 8));
    const element = { font: 'custom', h: glyphH };
    const lineH = glyphH + 2;
    const top = Math.max(0, Math.floor((h - words.length * lineH + 2) / 2));
    const lines = [];
    const glyphs = [];
    words.forEach((content, i) => {
      const y = top + i * lineH;
      const offsets = pixelTextOffsets(content, element, customFont);
      const startX = Math.round((w - pixelTextWidth(content, element, customFont)) / 2);
      lines.push({ x: 0, y, w, h: glyphH, align: 'center', content, font: 'custom' });
      [...content].forEach((ch, c) => {
        if (ch !== ' ') glyphs.push({ x: startX + offsets[c], y, w: offsets[c + 1] - offsets[c], h: glyphH });
      });
    });
    return { lines, glyphs };
  }
  const longest = Math.max(1, ...words.map((line) => line.length));
  let s = 1;
  for (let k = 4; k >= 1; k -= 1) {
    if (longest * FONT_ADVANCE * k - k <= w && words.length * (FONT_H + 2) * k <= h) { s = k; break; }
  }
  const lineH = (FONT_H + 2) * s;
  const top = Math.max(0, Math.floor((h - words.length * lineH) / 2) + s);
  const lines = [];
  const glyphs = [];
  words.forEach((content, i) => {
    const y = top + i * lineH;
    const advance = FONT_ADVANCE * s;
    const textW = content.length ? content.length * advance - s : 0;
    const startX = Math.round((w - textW) / 2);
    lines.push({ x: 0, y, w, h: (FONT_H + 1) * s, align: 'center', content });
    [...content].forEach((ch, c) => {
      if (ch !== ' ') glyphs.push({ x: startX + c * advance, y, w: advance, h: FONT_H * s });
    });
  });
  return { lines, glyphs };
}

/** How long a power effect plays, a splash of `glyphCount` characters. */
export function powerDuration(kind, { glyphCount = 5 } = {}) {
  if (kind === 'splash') return SPLASH_BLANK_MS + glyphCount * SPLASH_TYPE_MS + SPLASH_HOLD_MS + SPLASH_CLEAR_MS;
  return kind === 'off' ? 0 : (PIXEL_EFFECT_MS[kind] ?? 0);
}

/**
 * How far the screen is dimmed `elapsed` ms after the panel opened, 0 lit to 1 dark: the backlight
 * coming up first, or a VFD warming. The renderer lays it over the screen, as the LCD's dim is.
 */
export function powerDim(kind, elapsed) {
  const t = Math.max(0, num(elapsed, 0));
  if (kind === 'fade') return t >= FADE_LIGHT_MS ? 0 : 1 - ease(t / FADE_LIGHT_MS);
  if (kind === 'warmup') return t >= PIXEL_EFFECT_MS.warmup ? 0 : 0.85 * (1 - ease(t / PIXEL_EFFECT_MS.warmup));
  return 0;
}

/**
 * The frame `elapsed` ms after the panel opened, from the frame the display has composed:
 * `{ buf, done }`. `splash` is the splash's words drawn (a dot lit per entry, the lit colour) and
 * the boxes its typing reveals, from `splashLayout`.
 */
export function powerDots(kind, buf, w, h, elapsed, { splash = null } = {}) {
  const t = Math.max(0, num(elapsed, 0));
  const total = powerDuration(kind, { glyphCount: splash?.glyphs?.length ?? 5 });
  if (kind === 'off' || !(total > 0) || t >= total) return { buf, done: true };
  const out = new Uint16Array(w * h);
  if (kind === 'fade') {
    // The backlight first (powerDim), then the rows in bands, the top one first.
    const band = Math.max(1, h / FADE_BANDS);
    for (let y = 0; y < h; y += 1) {
      if (t < FADE_LIGHT_MS + Math.floor(y / band) * FADE_BAND_MS) continue;
      for (let x = 0; x < w; x += 1) out[y * w + x] = buf[y * w + x];
    }
  } else if (kind === 'selftest') {
    if (t < SELFTEST_LIT_MS) out.fill(1);
  } else if (kind === 'warmup') {
    return { buf, done: false };
  } else if (kind === 'crt') {
    const mid = Math.floor(h / 2);
    if (t < CRT_LINE_MS) {
      // A dot at the middle stretching out into a line across the tube.
      const half = Math.ceil(ease(t / CRT_LINE_MS) * (w / 2));
      for (let x = Math.max(0, Math.floor(w / 2) - half); x < Math.min(w, Math.ceil(w / 2) + half); x += 1) out[mid * w + x] = 1;
    } else {
      // The line opening out to the screen, its two edges lit as the beam's.
      const reach = Math.ceil(easeOutCubic(clamp01((t - CRT_LINE_MS) / (total - CRT_LINE_MS))) * (h / 2 + 1));
      for (let y = 0; y < h; y += 1) {
        const away = Math.abs(y - mid);
        if (away > reach) continue;
        for (let x = 0; x < w; x += 1) out[y * w + x] = away === reach || away === reach - 1 ? 1 : buf[y * w + x];
      }
    }
  } else if (kind === 'splash') {
    const glyphs = splash?.glyphs ?? [];
    const bits = splash?.bits;
    if (t >= SPLASH_BLANK_MS && t < total - SPLASH_CLEAR_MS && bits) {
      const typed = Math.floor((t - SPLASH_BLANK_MS) / SPLASH_TYPE_MS);
      glyphs.slice(0, typed).forEach((g) => {
        for (let y = Math.max(0, g.y); y < Math.min(h, g.y + g.h); y += 1) {
          for (let x = Math.max(0, g.x); x < Math.min(w, g.x + g.w); x += 1) if (bits[y * w + x]) out[y * w + x] = 1;
        }
      });
    }
  }
  return { buf: out, done: false };
}

// --- Change -----------------------------------------------------------------------------------

/**
 * Where two drawings of one element differ: the runs of columns (each widened to the columns either
 * side that both leave blank, which is where a glyph ends), left to right, and the rows the element
 * takes between them. `null` when they are the same.
 */
export function changeRuns(from, to, w, h) {
  const n = w * h;
  const a = from ?? new Uint8Array(n);
  const b = to ?? new Uint8Array(n);
  const differs = new Uint8Array(w);
  const inked = new Uint8Array(w);
  let top = h;
  let bottom = -1;
  let any = false;
  for (let y = 0; y < h; y += 1) {
    for (let x = 0; x < w; x += 1) {
      const i = y * w + x;
      const p = a[i] ? 1 : 0;
      const q = b[i] ? 1 : 0;
      if (p || q) {
        inked[x] = 1;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
      }
      if (p !== q) { differs[x] = 1; any = true; }
    }
  }
  if (!any) return null;
  const runs = [];
  for (let x = 0; x < w; x += 1) {
    if (!differs[x]) continue;
    let x0 = x;
    let x1 = x;
    while (x0 > 0 && inked[x0 - 1]) x0 -= 1;
    while (x1 < w - 1 && (inked[x1 + 1] || differs[x1 + 1])) x1 += 1;
    const last = runs[runs.length - 1];
    if (last && x0 <= last.x1 + 1) last.x1 = Math.max(last.x1, x1);
    else runs.push({ x0, x1 });
    x = x1;
  }
  return { runs, top, bottom };
}

/** Whether a change of this kind plays on an element that last changed `sinceLast` ms ago. A retype,
 *  a decode and a dissolve wait for a value being turned to settle, as the LCD's do. */
export function changePlays(kind, sinceLast) {
  if (kind === 'off') return false;
  if (kind === 'type' || kind === 'decode' || kind === 'dissolve') return !(sinceLast < QUIET_MS);
  return true;
}

/** How long a change plays over `runCount` changed runs. */
export function changeDuration(kind, runCount = 1) {
  const runs = Math.max(1, runCount);
  // A retype blanks what changed a step first, so a single character is typed over too.
  if (kind === 'type') return (runs + 1) * PIXEL_EFFECT_MS.type;
  if (kind === 'decode') return PIXEL_EFFECT_MS.decode + (runs - 1) * 40;
  return kind === 'off' ? 0 : (PIXEL_EFFECT_MS[kind] ?? 0);
}

/**
 * One element `elapsed` ms into a change from the drawing `from` to the drawing `to` (a dot lit per
 * entry): `{ bits, fade, done }`. `fade` (or null) is how bright each old dot still is, for a ghost;
 * outside the changed runs every dot is the new drawing's.
 */
export function changeDots(kind, from, to, w, h, elapsed, found = changeRuns(from, to, w, h)) {
  const t = Math.max(0, num(elapsed, 0));
  if (!found || kind === 'off') return { bits: to, fade: null, done: true };
  const { runs, top, bottom } = found;
  const total = changeDuration(kind, runs.length);
  if (t >= total) return { bits: to, fade: null, done: true };
  const a = from ?? new Uint8Array(w * h);
  const b = to ?? new Uint8Array(w * h);
  const bits = new Uint8Array(b);
  let fade = null;
  const rows = bottom - top + 1;
  const p = clamp01(t / (PIXEL_EFFECT_MS[kind] || total));
  runs.forEach((run, order) => {
    if (kind === 'roll') {
      // The new characters come up from under the old ones, which go up ahead of them, a dot at a time.
      const d = Math.round(ease(p) * (rows + 1));
      for (let y = top; y <= bottom; y += 1) {
        for (let x = run.x0; x <= run.x1; x += 1) {
          const k = y - top + d;
          const src = k < rows ? a[(top + k) * w + x] : (k - rows - 1 >= 0 ? b[(top + k - rows - 1) * w + x] : 0);
          bits[y * w + x] = src ? 1 : 0;
        }
      }
    } else if (kind === 'flash') {
      // What changed lights inverse a moment, a dot round it.
      for (let y = Math.max(0, top - 1); y <= Math.min(h - 1, bottom + 1); y += 1) {
        for (let x = Math.max(0, run.x0 - 1); x <= Math.min(w - 1, run.x1 + 1); x += 1) bits[y * w + x] = b[y * w + x] ? 0 : 1;
      }
    } else if (kind === 'type') {
      if (t >= (order + 1) * PIXEL_EFFECT_MS.type) return;
      for (let y = top; y <= bottom; y += 1) for (let x = run.x0; x <= run.x1; x += 1) bits[y * w + x] = 0;
    } else if (kind === 'ghost') {
      fade ??= new Float32Array(w * h);
      for (let y = top; y <= bottom; y += 1) {
        for (let x = run.x0; x <= run.x1; x += 1) {
          const i = y * w + x;
          if (a[i] && !b[i]) fade[i] = 1 - p;
        }
      }
    } else if (kind === 'decode') {
      // Scrambled, run by run, until each settles in its turn along the line.
      if (t >= PIXEL_EFFECT_MS.decode + order * 40) return;
      const step = Math.floor(t / 50);
      for (let y = top; y <= bottom; y += 1) {
        for (let x = run.x0; x <= run.x1; x += 1) bits[y * w + x] = noise(y * w + x, step + order * 31) < 0.42 ? 1 : 0;
      }
    } else if (kind === 'dissolve') {
      const span = (run.x1 - run.x0 + 1) * rows;
      for (let y = top; y <= bottom; y += 1) {
        for (let x = run.x0; x <= run.x1; x += 1) {
          const i = y * w + x;
          const at = (y - top) * (run.x1 - run.x0 + 1) + (x - run.x0);
          bits[i] = (scatteredRank(at, span) < p * span ? b[i] : a[i]) ? 1 : 0;
        }
      }
    }
  });
  return { bits, fade, done: false };
}

// --- Pages ------------------------------------------------------------------------------------

/** How long a page effect plays. */
export function pageDuration(kind) {
  if (kind === 'dissolve') return PIXEL_EFFECT_MS.pageDissolve;
  return DOT_PAGE_EFFECTS.includes(kind) ? PIXEL_EFFECT_MS[kind] : 0;
}

/**
 * The frame `elapsed` ms into a change of page, from the frame last drawn to the one composed now
 * (a palette index a dot; `mapFrom` turns an old index into this frame's): `{ buf, done }`.
 */
export function pageDots(kind, from, to, w, h, elapsed, mapFrom = (id) => id) {
  const t = Math.max(0, num(elapsed, 0));
  const total = pageDuration(kind);
  if (!(total > 0) || t >= total || !from || from.length !== w * h) return { buf: to, done: true };
  const p = clamp01(t / total);
  const n = w * h;
  const out = new Uint16Array(n);
  const old = (i) => (from[i] ? mapFrom(from[i]) : 0);
  if (kind === 'wipe') {
    const edge = Math.floor(easeOutCubic(p) * w);
    for (let y = 0; y < h; y += 1) {
      for (let x = 0; x < w; x += 1) {
        const i = y * w + x;
        out[i] = x < edge ? to[i] : x === edge ? 1 : old(i);
      }
    }
  } else if (kind === 'blank') {
    // A moment's clear between the pages.
  } else if (kind === 'dissolve') {
    for (let i = 0; i < n; i += 1) out[i] = scatteredRank(i, n) < p * n ? to[i] : old(i);
  } else if (kind === 'pixelate') {
    // The old page breaks into blocks that grow to eight dots, and the new one comes out of them.
    const coming = p >= 0.5;
    const size = Math.max(1, Math.round(1 + (coming ? 1 - (p - 0.5) * 2 : p * 2) * 7));
    for (let by = 0; by < h; by += size) {
      for (let bx = 0; bx < w; bx += size) {
        let lit = 0;
        let count = 0;
        let id = 0;
        for (let y = by; y < Math.min(h, by + size); y += 1) {
          for (let x = bx; x < Math.min(w, bx + size); x += 1) {
            const v = coming ? to[y * w + x] : old(y * w + x);
            count += 1;
            if (v) { lit += 1; if (!id) id = v; }
          }
        }
        const fill = lit * 3 >= count ? id : 0;
        for (let y = by; y < Math.min(h, by + size); y += 1) {
          for (let x = bx; x < Math.min(w, bx + size); x += 1) out[y * w + x] = fill;
        }
      }
    }
  } else {
    return { buf: to, done: true };
  }
  return { buf: out, done: false };
}

// --- Arrivals (a cascade, a slide in, a bounce in) ---------------------------------------------

/** The gap between one element's arrival and the next's. */
function arrivalStep(fx) {
  return fx?.page === 'cascade' ? PIXEL_EFFECT_MS.cascade : PIXEL_EFFECT_MS.entryStep;
}

/** Whether a page showing plays an arrival: a cascade, or elements that slide or drop in. */
export function arrives(fx) {
  return !!fx && (fx.page === 'cascade' || fx.entry === 'slide' || fx.entry === 'bounce');
}

/** How long `count` elements take to arrive. */
export function arrivalDuration(fx, count) {
  if (!arrives(fx)) return 0;
  const own = fx.entry === 'bounce' ? PIXEL_EFFECT_MS.bounce : fx.entry === 'slide' ? PIXEL_EFFECT_MS.slide : 0;
  return Math.max(0, count - 1) * arrivalStep(fx) + own;
}

/**
 * Element `index` (in paint order) `elapsed` ms after its page showed: `{ hidden, dx, dy }`, in
 * dots. A cascade shows each in its turn where it is; a slide brings it in from the left edge, a
 * bounce drops it from the top and lets it bounce, each eased to where it belongs.
 */
export function arrivalAt(fx, index, elapsed, { x = 0, y = 0, w = 0, h = 0 } = {}) {
  const rest = { hidden: false, dx: 0, dy: 0 };
  if (!arrives(fx)) return rest;
  const t = num(elapsed, Infinity) - Math.max(0, index) * arrivalStep(fx);
  if (fx.entry === 'slide') {
    const p = clamp01(t / PIXEL_EFFECT_MS.slide);
    return { hidden: t < 0, dx: p >= 1 ? 0 : -Math.round((x + Math.max(1, w) + 1) * (1 - easeOutCubic(p))), dy: 0 };
  }
  if (fx.entry === 'bounce') {
    const p = clamp01(t / PIXEL_EFFECT_MS.bounce);
    return { hidden: t < 0, dx: 0, dy: p >= 1 ? 0 : -Math.round((y + Math.max(1, h) + 1) * (1 - easeOutBounce(p))) };
  }
  return { hidden: t < 0, dx: 0, dy: 0 };
}

// --- Phosphor ---------------------------------------------------------------------------------

/**
 * A screen's phosphor, kept from frame to frame: when each dot went out and what colour it was, and
 * the marks dots lit a long while leave. `step` takes the frame just composed and gives back how
 * bright each dark dot still glows (`fade`, `fadeCss`), and whether that needs the next frame soon
 * (`busy`, an afterglow) or only now and then (`slow`, a mark healing).
 */
export function createPhosphor() {
  let n = 0;
  let lit;
  let since;
  let offAt;
  let css;
  let burn;
  let burnAt;
  let burnCss;
  const reset = (size) => {
    n = size;
    lit = new Uint8Array(n);
    since = new Float64Array(n);
    offAt = new Float64Array(n).fill(-Infinity);
    css = new Array(n);
    burn = new Uint8Array(n);
    burnAt = new Float64Array(n);
    burnCss = new Array(n);
  };
  return {
    step(buf, palette, now, { afterglowMs = 0, burnIn = false } = {}) {
      if (buf.length !== n) reset(buf.length);
      let fade = null;
      let fadeCss = null;
      let busy = false;
      let slow = false;
      for (let i = 0; i < n; i += 1) {
        const id = buf[i];
        if (id) {
          if (!lit[i]) { lit[i] = 1; since[i] = now; }
          css[i] = palette[id];
          continue;
        }
        if (lit[i]) {
          lit[i] = 0;
          offAt[i] = now;
          if (burnIn && now - since[i] >= BURN_AFTER_MS) { burn[i] = 1; burnAt[i] = now; burnCss[i] = css[i]; }
        }
        let level = 0;
        let colour = '';
        if (afterglowMs > 0) {
          const glow = 1 - (now - offAt[i]) / afterglowMs;
          if (glow > 0) { level = glow; colour = css[i]; busy = true; }
        }
        if (burn[i]) {
          const mark = burnIn ? BURN_LEVEL * (1 - (now - burnAt[i]) / BURN_HEAL_MS) : 0;
          if (mark <= 0) burn[i] = 0;
          else {
            slow = true;
            if (mark > level) { level = mark; colour = burnCss[i]; }
          }
        }
        if (level > 0) {
          fade ??= new Float32Array(n);
          fadeCss ??= new Array(n);
          fade[i] = level;
          fadeCss[i] = colour;
        }
      }
      return { fade, fadeCss, busy, slow };
    },
    reset() { reset(0); },
  };
}

// --- Test signal ------------------------------------------------------------------------------

/**
 * The level an element with nothing behind it plays in Preview, 0 to 1: the Meter's test signal,
 * each element `index` a while behind the one before, so a row of bars does not move as one.
 */
export function pixelTestLevel(kind, t, index = 0) {
  if (!PIXEL_TEST_SIGNALS.includes(String(kind ?? '')) || !kind) return null;
  return meterTestLevel(kind, num(t, 0) + Math.max(0, index) * 1370);
}

/** A stepped reading for words with nothing behind them: a new value every 1.2 s, 0 to 127. */
export function pixelTestReading(kind, t, index = 0) {
  if (!kind) return null;
  const step = Math.floor((num(t, 0) + index * 517) / 1200);
  return Math.round(noise(index * 97, step) * 127);
}
