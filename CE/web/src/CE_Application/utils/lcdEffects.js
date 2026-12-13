/**
 * lcdEffects.js — what plays in an LCD's screen itself, a cell at a time: the LCD's Screen effects
 * (the Components showcase's LCD, phase 2: docs/design/component-presets.md, The LCD display).
 *
 * The LCD draws a grid of character cells (editor/LcdDisplayRenderer.svelte), whatever it is set to
 * show: lines with tokens, zones and pages, a menu, a name being edited, on a character, a segment or
 * a graphic panel. All of it is one grid of characters by the time it is drawn, so these act there,
 * and every way of setting a display up gets them. Four moments, each the display's own:
 *
 *   power      the panel opens: the backlight fades up and the rows come on, a row of solid blocks
 *              (an HD44780 before it is set up), a VFD warming, or a splash line typed and held
 *   change     its words change: only the cells that changed roll, flash, retype, fade their old
 *              character away (a slow LCD's ghosting) or flicker through other glyphs
 *   page       its page changes (a selector, an overlay, a soft key): wiped in a column at a time,
 *              slid in, blanked a moment, or dissolved in a scattered order
 *   backlight  it dims when nothing new has come for a while, and flashes as a message comes up
 *
 * The rules (decided with the owner): nothing leaves its cell, nothing takes a colour the screen does
 * not have, each plays once and settles in a fraction of a second, and a value turned without stopping
 * only rolls the cells that change (a retype or a decode waits for it to settle, `QUIET_MS`).
 *
 * Pure: a grid is rows of single characters, times are milliseconds; the renderer keeps the clock.
 */
import { scatteredRank } from './optionStagger.js';

export const POWER_EFFECTS = Object.freeze(['off', 'fade', 'selftest', 'warmup', 'splash']);
export const CHANGE_EFFECTS = Object.freeze(['off', 'roll', 'flash', 'type', 'ghost', 'decode']);
export const PAGE_EFFECTS = Object.freeze(['off', 'wipe', 'slide', 'blank', 'dissolve']);

export const POWER_LABELS = Object.freeze({ off: 'None', fade: 'Power on', selftest: 'Self-test', warmup: 'Warm up', splash: 'Boot splash' });
export const CHANGE_LABELS = Object.freeze({ off: 'None', roll: 'Roll digits', flash: 'Flash field', type: 'Type over', ghost: 'Ghosting', decode: 'Decode' });
export const PAGE_LABELS = Object.freeze({ off: 'None', wipe: 'Wipe', slide: 'Slide', blank: 'Blank', dissolve: 'Dissolve' });

/** How long each plays, in ms. A retype and a decode also wait their turn along the changed run. */
export const EFFECT_MS = Object.freeze({
  fade: 900, selftest: 760, warmup: 1200,
  roll: 200, flash: 260, type: 45, ghost: 320, decode: 300,
  wipe: 280, slide: 300, blank: 140, dissolve: 340,
});

/** A change that comes this soon after the last on its row is part of a turn, not a new value. */
export const QUIET_MS = 180;

/** The glyphs a decode flickers through: what a character LCD's font has, letters and figures. */
const DECODE_GLYPHS = 'ABCDEFGHJKLMNPQRSTUVWXYZ0123456789#%&*+=<>?';
const BLOCK = '█';
const SPLASH_BLANK_MS = 220;
const SPLASH_TYPE_MS = 45;
const SPLASH_HOLD_MS = 900;
const SPLASH_CLEAR_MS = 120;
const FADE_LIGHT_MS = 450;
const FADE_ROW_MS = 140;

const clamp01 = (n) => (n < 0 ? 0 : n > 1 ? 1 : n);
const num = (value, fallback) => {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
};
const blankRow = (cols) => Array.from({ length: cols }, () => ' ');
const blankGrid = (rows, cols) => Array.from({ length: rows }, () => blankRow(cols));
const ease = (p) => 1 - (1 - p) * (1 - p);

/** A display's Screen effects as its settings give them, or null where none is set. */
export function screenEffectsOf(display = {}) {
  const pick = (value, list) => (list.includes(String(value ?? 'off')) ? String(value ?? 'off') : 'off');
  const fx = {
    power: pick(display.powerOn, POWER_EFFECTS),
    change: pick(display.changeEffect, CHANGE_EFFECTS),
    page: pick(display.pageEffect, PAGE_EFFECTS),
    idleDim: Math.max(0, Math.min(600, num(display.idleDim, 0))),
    idleLevel: clamp01(num(display.idleLevel, 30) / 100),
    messageFlash: display.messageFlash === true,
    splash: String(display.splashText ?? ''),
  };
  const any = fx.power !== 'off' || fx.change !== 'off' || fx.page !== 'off' || fx.idleDim > 0 || fx.messageFlash;
  return any ? fx : null;
}

/** A boot splash's rows: its text, '|' between rows, each centred in the width; READY when empty. */
export function splashRows(text, rows, cols) {
  const lines = String(text ?? '').split('|').map((line) => line.trim()).filter((line, i, all) => line || i < all.length - 1);
  const words = lines.length && lines.some(Boolean) ? lines : ['READY'];
  const top = Math.max(0, Math.floor((rows - Math.min(rows, words.length)) / 2));
  const grid = blankGrid(rows, cols);
  words.slice(0, rows).forEach((line, i) => {
    const chars = [...line].slice(0, cols);
    const left = Math.floor((cols - chars.length) / 2);
    chars.forEach((ch, c) => { grid[top + i][left + c] = ch; });
  });
  return grid;
}

/** How long a power effect plays on a screen this size. */
export function powerDuration(kind, { rows = 2, splash = '', cols = 16 } = {}) {
  if (kind === 'fade') return FADE_LIGHT_MS + rows * FADE_ROW_MS + 120;
  if (kind === 'splash') {
    const typed = splashRows(splash, rows, cols).flat().filter((ch) => ch !== ' ').length;
    return SPLASH_BLANK_MS + typed * SPLASH_TYPE_MS + SPLASH_HOLD_MS + SPLASH_CLEAR_MS;
  }
  return EFFECT_MS[kind] ?? 0;
}

/**
 * The screen `elapsed` ms after the panel opened: `{ grid, dim, done }`. `dim` is how far the screen
 * is dimmed, 0 lit to 1 dark: the backlight coming up, a VFD warming.
 */
export function powerFrame(kind, grid, elapsed, { rows = grid.length, cols = grid[0]?.length ?? 16, splash = '' } = {}) {
  const t = Math.max(0, num(elapsed, 0));
  const total = powerDuration(kind, { rows, cols, splash });
  if (kind === 'off' || !(total > 0) || t >= total) return { grid, dim: 0, done: true };
  if (kind === 'fade') {
    // The backlight first, then the rows, the top one first.
    const dim = 1 - ease(clamp01(t / FADE_LIGHT_MS));
    const shown = grid.map((row, r) => (t >= FADE_LIGHT_MS + r * FADE_ROW_MS ? row : blankRow(cols)));
    return { grid: shown, dim, done: false };
  }
  if (kind === 'selftest') {
    // As an HD44780 shows before it is set up: the first row all solid blocks, the rest blank.
    return { grid: grid.map((_, r) => (r === 0 ? Array.from({ length: cols }, () => BLOCK) : blankRow(cols))), dim: 0, done: false };
  }
  if (kind === 'warmup') return { grid, dim: 0.85 * (1 - ease(clamp01(t / total))), done: false };
  if (kind === 'splash') {
    const words = splashRows(splash, rows, cols);
    if (t < SPLASH_BLANK_MS) return { grid: blankGrid(rows, cols), dim: 0, done: false };
    const typedUntil = Math.floor((t - SPLASH_BLANK_MS) / SPLASH_TYPE_MS);
    const holdEnds = total - SPLASH_CLEAR_MS;
    if (t >= holdEnds) return { grid: blankGrid(rows, cols), dim: 0, done: false };
    let n = 0;
    const shown = words.map((row) => row.map((ch) => {
      if (ch === ' ') return ' ';
      const show = n < typedUntil;
      n += 1;
      return show ? ch : ' ';
    }));
    return { grid: shown, dim: 0, done: false };
  }
  return { grid, dim: 0, done: true };
}

/**
 * The cells that differ between two grids, row by row, each with its place along its row's changed
 * run (`order`), which a retype and a decode go along. Rows listed in `skipRows` (a line that scrolls)
 * are left out.
 */
export function changedCells(before, after, skipRows = new Set()) {
  const out = [];
  const rows = Math.min(before?.length ?? 0, after?.length ?? 0);
  for (let r = 0; r < rows; r += 1) {
    if (skipRows.has(r)) continue;
    const a = before[r] ?? [];
    const b = after[r] ?? [];
    let order = 0;
    for (let c = 0; c < Math.max(a.length, b.length); c += 1) {
      const from = a[c] ?? ' ';
      const to = b[c] ?? ' ';
      if (from !== to) out.push({ row: r, col: c, from, to, order: order++ });
    }
  }
  return out;
}

/**
 * What a retype or a decode plays once a value turned without stopping settles: the cells of row
 * `row` that differ between what it said before the turn and what it says now, in order along it.
 * The turn's own steps played nothing (`changePlays`), so this is the one time it plays.
 */
export function settledCells(before, after, row) {
  return changedCells([before ?? []], [after ?? []]).map((cell) => ({ ...cell, row }));
}

/** Whether a change of this kind plays on a row that last changed `sinceLast` ms ago. */
export function changePlays(kind, sinceLast) {
  if (kind === 'off') return false;
  if (kind === 'type' || kind === 'decode') return !(sinceLast < QUIET_MS);
  return true;
}

/** How long one changed cell plays, after its turn along the run. */
export function changeDuration(kind, order = 0) {
  if (kind === 'type') return (order + 1) * EFFECT_MS.type;
  if (kind === 'decode') return EFFECT_MS.decode + order * 40;
  return EFFECT_MS[kind] ?? 0;
}

/**
 * One changed cell `elapsed` ms into its change: what it draws. `ch` is the character in it; `roll`
 * (0 to 1) how far the new character has rolled up into it, the old one going ahead of it; `invert`
 * the cell lit as a soft key is when pressed; `ghost` the old character still fading out, 1 to 0.
 * `glyphOnly` (a graphic panel, which draws its cells into a bitmap) keeps to what a character alone
 * can say: a roll changes at its middle, a flash blanks, a ghost is gone at once.
 */
export function changeFrame(kind, { from, to, order = 0 }, elapsed, { glyphOnly = false, segment = false } = {}) {
  const t = Math.max(0, num(elapsed, 0));
  const total = changeDuration(kind, order);
  if (kind === 'off' || t >= total) return { ch: to, done: true };
  const p = clamp01(t / (EFFECT_MS[kind] || total));
  if (kind === 'roll') return glyphOnly ? { ch: p < 0.5 ? from : to, done: false } : { ch: to, from, roll: ease(p), done: false };
  if (kind === 'flash') return glyphOnly || segment ? { ch: p < 0.5 ? ' ' : to, done: false } : { ch: to, invert: true, done: false };
  if (kind === 'ghost') return glyphOnly ? { ch: to, done: true } : { ch: to, from, ghost: 1 - p, done: false };
  if (kind === 'type') return { ch: t < order * EFFECT_MS.type ? ' ' : to, done: false };
  if (kind === 'decode') {
    if (to === ' ') return { ch: ' ', done: false };
    const step = Math.floor(t / 50);
    return { ch: DECODE_GLYPHS[(order * 7 + step * 13 + to.charCodeAt(0)) % DECODE_GLYPHS.length], done: false };
  }
  return { ch: to, done: true };
}

/**
 * The screen `elapsed` ms into a page change, from the page that was drawn to the one that is:
 * `{ grid, done }`. Every cell shows the old page's character or the new one's (or a blank), so it
 * plays on a character, a segment and a graphic panel alike.
 */
export function pageFrame(kind, from, to, elapsed) {
  const t = Math.max(0, num(elapsed, 0));
  const total = EFFECT_MS[kind] ?? 0;
  if (kind === 'off' || !(total > 0) || t >= total || !from?.length) return { grid: to, done: true };
  const rows = to.length;
  const cols = to[0]?.length ?? 0;
  const p = clamp01(t / total);
  const old = (r, c) => from[r]?.[c] ?? ' ';
  if (kind === 'wipe') {
    const edge = Math.floor(p * cols);
    return { grid: to.map((row, r) => row.map((ch, c) => (c < edge ? ch : old(r, c)))), done: false };
  }
  if (kind === 'slide') {
    // The new page comes in from the right a column at a time, pushing the old one off to the left.
    const shift = Math.min(cols, Math.round(ease(p) * cols));
    return { grid: to.map((row, r) => row.map((_, c) => (c + shift < cols ? old(r, c + shift) : row[c + shift - cols]))), done: false };
  }
  if (kind === 'blank') return { grid: blankGrid(rows, cols), done: false };
  if (kind === 'dissolve') {
    const n = rows * cols;
    return { grid: to.map((row, r) => row.map((ch, c) => (scatteredRank(r * cols + c, n) < p * n ? ch : old(r, c)))), done: false };
  }
  return { grid: to, done: true };
}

/** How dimmed the screen is for want of anything new: 0 lit to `1 - idleLevel` at the darkest. */
export function idleDim(fx, sinceActivity) {
  if (!fx || !(fx.idleDim > 0)) return 0;
  const after = num(sinceActivity, 0) - fx.idleDim * 1000;
  if (after <= 0) return 0;
  return (1 - fx.idleLevel) * ease(clamp01(after / 700));
}

/** How bright a message's flash is `elapsed` ms after it came up: two pulses, 0 to 1. */
export const FLASH_MS = 520;
export function messageFlash(elapsed) {
  const t = num(elapsed, -1);
  if (t < 0 || t >= FLASH_MS) return 0;
  const p = (t % (FLASH_MS / 2)) / (FLASH_MS / 2);
  return Math.sin(p * Math.PI);
}
