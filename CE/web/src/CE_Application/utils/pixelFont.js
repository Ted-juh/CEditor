// Hand-designed 5×7 bitmap pixel font (the classic HD44780/SSD1306 matrix).
// Browser vector fonts antialias, so thresholding them to 1-bit at 6-10px
// mangles glyphs; a bitmap font is exact at scale 1 and stays crisp at any
// integer scale. Pure module (no DOM) so it is unit-testable.

export const FONT_W = 5;
export const FONT_H = 7;
export const FONT_ADVANCE = 6; // 5px glyph + 1px gap

export function withPixelCustomFontSource(customFont, src) {
  // A new sheet's glyphs are not the old one's: widths measured from the old sheet would space the
  // new one wrongly, so they go with it. Spacing it proportionally again measures the new sheet.
  const { widths: _widths, lefts: _lefts, ...kept } = customFont ?? {};
  return {
    glyphW: 6,
    glyphH: 8,
    cols: 16,
    first: 32,
    ...kept,
    src: String(src ?? ''),
  };
}

// --- Proportional custom fonts ---------------------------------------------
//
// A sheet's cells are all one size, and a font drawn in them at one advance each spaces an i as
// widely as an M: a typeface made for proportional spacing reads as "Pu l s e". So a custom font
// may carry `widths`, one per glyph from `first` (and `lefts`, the column its ink starts at in its
// cell, 0 when left out). With them, each glyph is drawn from its left column for its width, and
// the next starts one dot after it. Without them a font is fixed-pitch, as it always was.
//
// Every place that lays a line out (drawing, wrapping, a marquee's window, an auto-sized box, the
// edit caret) asks `pixelTextOffsets`, so they cannot disagree about where a character is.

/** True when a custom font carries per-glyph widths. */
export function isProportionalFont(customFont) {
  return Array.isArray(customFont?.widths) && customFont.widths.length > 0;
}

/** { left, width } of a character's ink in its cell, in unscaled dots. */
export function customGlyphSpan(customFont, ch) {
  const glyphW = Math.max(2, Math.round(Number(customFont?.glyphW) || 6));
  if (!isProportionalFont(customFont)) return { left: 0, width: glyphW };
  const first = Math.max(0, Math.round(Number(customFont?.first) || 32));
  const span = (code) => {
    const i = code - first;
    const w = Number(customFont.widths[i]);
    if (!(i >= 0 && Number.isFinite(w))) return null;
    const left = Number(customFont.lefts?.[i]);
    const l = Number.isFinite(left) ? Math.max(0, Math.min(glyphW - 1, Math.round(left))) : 0;
    return { left: l, width: Math.max(0, Math.min(glyphW - l, Math.round(w))) };
  };
  const str = String(ch ?? ' ');
  // As the renderer finds a glyph: the character, else its capital.
  return span(str.charCodeAt(0)) ?? span(str.toUpperCase().charCodeAt(0)) ?? { left: 0, width: glyphW };
}

/**
 * Where each character of a line starts, in grid dots from the line's start: n + 1 numbers, the
 * last where a character after the line would start. A line's width is its last offset less one
 * gap (`pixelTextWidth`).
 */
export function pixelTextOffsets(text, element, customFont = null) {
  const str = String(text ?? '');
  const { scale, advance } = pixelTextMetrics(element, customFont);
  const out = [0];
  const proportional = element?.font === 'custom' && customFont?.src && isProportionalFont(customFont);
  let x = 0;
  for (let i = 0; i < str.length; i += 1) {
    x += proportional ? (customGlyphSpan(customFont, str[i]).width + 1) * scale : advance;
    out.push(x);
  }
  return out;
}

/** A line's drawn width in grid dots. */
export function pixelTextWidth(text, element, customFont = null) {
  const offsets = pixelTextOffsets(text, element, customFont);
  return offsets.length > 1 ? offsets[offsets.length - 1] - pixelTextMetrics(element, customFont).scale : 0;
}

/** How many characters of a line, from its start, fit in `boxW` dots (at least 0). */
export function pixelCharsThatFit(text, boxW, element, customFont = null) {
  const offsets = pixelTextOffsets(text, element, customFont);
  const { scale } = pixelTextMetrics(element, customFont);
  let n = 0;
  while (n + 1 < offsets.length && offsets[n + 1] - scale <= boxW) n += 1;
  return n;
}

/** The character boundary nearest to `x` dots from a line's start (0 … length). */
export function pixelCharIndexAt(text, x, element, customFont = null) {
  const offsets = pixelTextOffsets(text, element, customFont);
  let best = 0;
  for (let i = 1; i < offsets.length; i += 1) {
    if (Math.abs(offsets[i] - x) < Math.abs(offsets[best] - x)) best = i;
  }
  return best;
}

/**
 * Word-wrap a string into lines no wider than `boxW` dots, honouring explicit newlines and
 * hard-breaking a word wider than the line. For a fixed-pitch font this is a wrap at
 * floor((boxW + scale) / advance) characters, as it was before fonts could be proportional.
 */
export function wrapPixelText(str, boxW, element, customFont = null) {
  const fits = (line) => pixelTextWidth(line, element, customFont) <= boxW;
  const out = [];
  for (const rawLine of String(str ?? '').split('\n')) {
    if (boxW <= 0) { out.push(rawLine); continue; }
    let cur = '';
    for (const word of rawLine.split(' ')) {
      if (cur === '') cur = word;
      else if (fits(cur + ' ' + word)) cur += ' ' + word;
      else { out.push(cur); cur = word; }
      while (!fits(cur) && cur.length > 1) {
        const n = Math.max(1, pixelCharsThatFit(cur, boxW, element, customFont));
        out.push(cur.slice(0, n)); cur = cur.slice(n);
      }
    }
    out.push(cur);
  }
  return out.length ? out : [''];
}

/**
 * Measure a sheet's glyphs for proportional spacing: `lit(x, y)` says whether the sheet's dot at
 * (x, y) is lit. Each glyph's ink runs from its leftmost lit column to its rightmost; a glyph with
 * none (the space) is given half the sheet's median glyph width, about a typeface's own space (a
 * share of the cell's height would count the room below the line that tall cells keep for g and y).
 * Returns { widths, lefts }, one entry per cell.
 */
export function measureGlyphSpans(lit, { glyphW, glyphH, cols, count }) {
  const widths = []; const lefts = [];
  for (let i = 0; i < count; i += 1) {
    const cx = (i % cols) * glyphW; const cy = Math.floor(i / cols) * glyphH;
    let lo = -1; let hi = -1;
    for (let x = 0; x < glyphW; x += 1) {
      for (let y = 0; y < glyphH; y += 1) {
        if (lit(cx + x, cy + y)) { if (lo < 0) lo = x; hi = x; break; }
      }
    }
    if (lo < 0) { widths.push(null); lefts.push(0); }
    else { widths.push(hi - lo + 1); lefts.push(lo); }
  }
  const inked = widths.filter((w) => w !== null).sort((a, b) => a - b);
  const median = inked.length ? inked[Math.floor(inked.length / 2)] : glyphW;
  const space = Math.max(1, Math.round(median / 2));
  return { widths: widths.map((w) => (w === null ? space : w)), lefts };
}

// Match the canvas's integer-scaled glyphs when wrapping, selecting or editing
// a pixel text element. Custom sheets have their own cell dimensions.
export function pixelTextMetrics(element, customFont = null) {
  const number = (value, fallback) => Number.isFinite(Number(value)) ? Number(value) : fallback;
  const custom = element?.font === 'custom' && customFont?.src;
  const glyphW = custom ? Math.max(2, Math.round(number(customFont.glyphW, 6))) : FONT_W;
  const glyphH = custom ? Math.max(2, Math.round(number(customFont.glyphH, 8))) : FONT_H;
  const cellH = custom ? glyphH : FONT_H + 1;
  const scale = Math.max(1, Math.floor(Math.max(3, Math.round(number(element?.h, 8))) / cellH));
  return { scale, advance: (glyphW + 1) * scale, height: glyphH * scale };
}

// Glyphs as 7 rows of 5 chars ('#' = lit). Lowercase falls back to uppercase.
const GLYPHS = {
  ' ': ['.....', '.....', '.....', '.....', '.....', '.....', '.....'],
  A: ['.###.', '#...#', '#...#', '#####', '#...#', '#...#', '#...#'],
  B: ['####.', '#...#', '#...#', '####.', '#...#', '#...#', '####.'],
  C: ['.###.', '#...#', '#....', '#....', '#....', '#...#', '.###.'],
  D: ['###..', '#..#.', '#...#', '#...#', '#...#', '#..#.', '###..'],
  E: ['#####', '#....', '#....', '####.', '#....', '#....', '#####'],
  F: ['#####', '#....', '#....', '####.', '#....', '#....', '#....'],
  G: ['.###.', '#...#', '#....', '#.###', '#...#', '#...#', '.####'],
  H: ['#...#', '#...#', '#...#', '#####', '#...#', '#...#', '#...#'],
  I: ['.###.', '..#..', '..#..', '..#..', '..#..', '..#..', '.###.'],
  J: ['..###', '....#', '....#', '....#', '....#', '#...#', '.###.'],
  K: ['#...#', '#..#.', '#.#..', '##...', '#.#..', '#..#.', '#...#'],
  L: ['#....', '#....', '#....', '#....', '#....', '#....', '#####'],
  M: ['#...#', '##.##', '#.#.#', '#.#.#', '#...#', '#...#', '#...#'],
  N: ['#...#', '##..#', '#.#.#', '#..##', '#...#', '#...#', '#...#'],
  O: ['.###.', '#...#', '#...#', '#...#', '#...#', '#...#', '.###.'],
  P: ['####.', '#...#', '#...#', '####.', '#....', '#....', '#....'],
  Q: ['.###.', '#...#', '#...#', '#...#', '#.#.#', '#..#.', '.##.#'],
  R: ['####.', '#...#', '#...#', '####.', '#.#..', '#..#.', '#...#'],
  S: ['.####', '#....', '#....', '.###.', '....#', '....#', '####.'],
  T: ['#####', '..#..', '..#..', '..#..', '..#..', '..#..', '..#..'],
  U: ['#...#', '#...#', '#...#', '#...#', '#...#', '#...#', '.###.'],
  V: ['#...#', '#...#', '#...#', '#...#', '#...#', '.#.#.', '..#..'],
  W: ['#...#', '#...#', '#...#', '#.#.#', '#.#.#', '##.##', '#...#'],
  X: ['#...#', '#...#', '.#.#.', '..#..', '.#.#.', '#...#', '#...#'],
  Y: ['#...#', '#...#', '.#.#.', '..#..', '..#..', '..#..', '..#..'],
  Z: ['#####', '....#', '...#.', '..#..', '.#...', '#....', '#####'],
  '0': ['.###.', '#...#', '#..##', '#.#.#', '##..#', '#...#', '.###.'],
  '1': ['..#..', '.##..', '..#..', '..#..', '..#..', '..#..', '.###.'],
  '2': ['.###.', '#...#', '....#', '..##.', '.#...', '#....', '#####'],
  '3': ['#####', '...#.', '..#..', '...#.', '....#', '#...#', '.###.'],
  '4': ['...#.', '..##.', '.#.#.', '#..#.', '#####', '...#.', '...#.'],
  '5': ['#####', '#....', '####.', '....#', '....#', '#...#', '.###.'],
  '6': ['..##.', '.#...', '#....', '####.', '#...#', '#...#', '.###.'],
  '7': ['#####', '....#', '...#.', '..#..', '.#...', '.#...', '.#...'],
  '8': ['.###.', '#...#', '#...#', '.###.', '#...#', '#...#', '.###.'],
  '9': ['.###.', '#...#', '#...#', '.####', '....#', '...#.', '.##..'],
  '.': ['.....', '.....', '.....', '.....', '.....', '.##..', '.##..'],
  ',': ['.....', '.....', '.....', '.....', '.##..', '..#..', '.#...'],
  ':': ['.....', '.##..', '.##..', '.....', '.##..', '.##..', '.....'],
  ';': ['.....', '.##..', '.##..', '.....', '.##..', '..#..', '.#...'],
  '!': ['..#..', '..#..', '..#..', '..#..', '..#..', '.....', '..#..'],
  '?': ['.###.', '#...#', '....#', '..##.', '..#..', '.....', '..#..'],
  "'": ['..#..', '..#..', '.....', '.....', '.....', '.....', '.....'],
  '"': ['.#.#.', '.#.#.', '.....', '.....', '.....', '.....', '.....'],
  '-': ['.....', '.....', '.....', '#####', '.....', '.....', '.....'],
  '_': ['.....', '.....', '.....', '.....', '.....', '.....', '#####'],
  '+': ['.....', '..#..', '..#..', '#####', '..#..', '..#..', '.....'],
  '=': ['.....', '.....', '#####', '.....', '#####', '.....', '.....'],
  '/': ['....#', '....#', '...#.', '..#..', '.#...', '#....', '#....'],
  '\\': ['#....', '#....', '.#...', '..#..', '...#.', '....#', '....#'],
  '(': ['...#.', '..#..', '.#...', '.#...', '.#...', '..#..', '...#.'],
  ')': ['.#...', '..#..', '...#.', '...#.', '...#.', '..#..', '.#...'],
  '[': ['.###.', '.#...', '.#...', '.#...', '.#...', '.#...', '.###.'],
  ']': ['.###.', '...#.', '...#.', '...#.', '...#.', '...#.', '.###.'],
  '<': ['...#.', '..#..', '.#...', '#....', '.#...', '..#..', '...#.'],
  '>': ['.#...', '..#..', '...#.', '....#', '...#.', '..#..', '.#...'],
  '%': ['##..#', '##..#', '...#.', '..#..', '.#...', '#..##', '#..##'],
  '*': ['.....', '#.#.#', '.###.', '#####', '.###.', '#.#.#', '.....'],
  '#': ['.#.#.', '.#.#.', '#####', '.#.#.', '#####', '.#.#.', '.#.#.'],
  '@': ['.###.', '#...#', '#.###', '#.#.#', '#.###', '#....', '.###.'],
  '°': ['.##..', '#..#.', '.##..', '.....', '.....', '.....', '.....'],
  '★': ['..#..', '..#..', '#####', '.###.', '.#.#.', '#...#', '.....'],
  // Lowercase (HD44780-style x-height glyphs). Distinct from uppercase so mixed
  // case reads properly instead of everything folding to caps.
  a: ['.....', '.....', '.###.', '....#', '.####', '#...#', '.####'],
  b: ['#....', '#....', '####.', '#...#', '#...#', '#...#', '####.'],
  c: ['.....', '.....', '.###.', '#....', '#....', '#...#', '.###.'],
  d: ['....#', '....#', '.####', '#...#', '#...#', '#...#', '.####'],
  e: ['.....', '.....', '.###.', '#...#', '#####', '#....', '.###.'],
  f: ['..##.', '.#..#', '.#...', '###..', '.#...', '.#...', '.#...'],
  g: ['.....', '.####', '#...#', '#...#', '.####', '....#', '.###.'],
  h: ['#....', '#....', '####.', '#...#', '#...#', '#...#', '#...#'],
  i: ['..#..', '.....', '.##..', '..#..', '..#..', '..#..', '.###.'],
  j: ['...#.', '.....', '...#.', '...#.', '...#.', '#..#.', '.##..'],
  k: ['#....', '#....', '#..#.', '#.#..', '##...', '#.#..', '#..#.'],
  l: ['.##..', '..#..', '..#..', '..#..', '..#..', '..#..', '.###.'],
  m: ['.....', '.....', '##.#.', '#.#.#', '#.#.#', '#...#', '#...#'],
  n: ['.....', '.....', '####.', '#...#', '#...#', '#...#', '#...#'],
  o: ['.....', '.....', '.###.', '#...#', '#...#', '#...#', '.###.'],
  p: ['.....', '####.', '#...#', '#...#', '####.', '#....', '#....'],
  q: ['.....', '.####', '#...#', '#...#', '.####', '....#', '....#'],
  r: ['.....', '.....', '#.##.', '##..#', '#....', '#....', '#....'],
  s: ['.....', '.....', '.####', '#....', '.###.', '....#', '####.'],
  t: ['.#...', '.#...', '###..', '.#...', '.#...', '.#..#', '..##.'],
  u: ['.....', '.....', '#...#', '#...#', '#...#', '#..##', '.##.#'],
  v: ['.....', '.....', '#...#', '#...#', '#...#', '.#.#.', '..#..'],
  w: ['.....', '.....', '#...#', '#...#', '#.#.#', '#.#.#', '.#.#.'],
  x: ['.....', '.....', '#...#', '.#.#.', '..#..', '.#.#.', '#...#'],
  y: ['.....', '#...#', '#...#', '#...#', '.####', '....#', '.###.'],
  z: ['.....', '.....', '#####', '...#.', '..#..', '.#...', '#####'],
  // --- Icon glyphs (transport / UI symbols). Addressed by the chars below and
  // exposed by name through ICON_GLYPHS so an 'icon' element can pick them. ---
  '▶': ['.#...', '.##..', '.###.', '.####', '.###.', '.##..', '.#...'], // ▶ play/right
  '◀': ['...#.', '..##.', '.###.', '####.', '.###.', '..##.', '...#.'], // ◀ left
  '⏸': ['.....', '##.##', '##.##', '##.##', '##.##', '##.##', '.....'], // ⏸ pause
  '■': ['.....', '#####', '#####', '#####', '#####', '#####', '.....'], // ■ stop
  '●': ['.....', '.###.', '#####', '#####', '#####', '.###.', '.....'], // ● record/dot
  '○': ['.....', '.###.', '#...#', '#...#', '#...#', '.###.', '.....'], // ○ hollow
  '▲': ['..#..', '..#..', '.###.', '.###.', '#####', '#####', '.....'], // ▲ up
  '▼': ['.....', '#####', '#####', '.###.', '.###.', '..#..', '..#..'], // ▼ down
  '→': ['.....', '..#..', '...#.', '#####', '...#.', '..#..', '.....'], // → arrowRight
  '←': ['.....', '..#..', '.#...', '#####', '.#...', '..#..', '.....'], // ← arrowLeft
  '↑': ['..#..', '.###.', '#.#.#', '..#..', '..#..', '..#..', '.....'], // ↑ arrowUp
  '↓': ['.....', '..#..', '..#..', '#.#.#', '.###.', '..#..', '..#..'], // ↓ arrowDown
  '♪': ['...#.', '...##', '...#.', '...#.', '.###.', '###..', '.#...'], // ♪ note
  '♥': ['.....', '.#.#.', '#####', '#####', '.###.', '..#..', '.....'], // ♥ heart
  '✓': ['.....', '....#', '...##', '##.#.', '.###.', '..#..', '.....'], // ✓ check
  '✗': ['.....', '#...#', '.#.#.', '..#..', '.#.#.', '#...#', '.....'], // ✕ cross
  '⚠': ['..#..', '..#..', '.#.#.', '.#.#.', '##.##', '#####', '.....'], // ⚠ warning
};

// Named icons an 'icon' element can pick; each maps to a glyph char above.
export const ICON_GLYPHS = {
  play: '▶', pause: '⏸', stop: '■', record: '●',
  up: '▲', down: '▼', left: '◀', right: '▶',
  arrowUp: '↑', arrowDown: '↓', arrowLeft: '←', arrowRight: '→',
  circle: '○', dot: '●', note: '♪', heart: '♥',
  check: '✓', cross: '✗', warning: '⚠', star: '★',
  degree: '°',
};

// Vertical eighth-blocks fill from the bottom; left-blocks fill from the left.
const VERT_BLOCKS = '▁▂▃▄▅▆▇█';
const LEFT_BLOCKS = '▏▎▍▌▋▊▉';

function blockGlyph(ch) {
  const vi = VERT_BLOCKS.indexOf(ch);
  if (vi >= 0) {
    const fillRows = Math.max(1, Math.round(((vi + 1) * FONT_H) / 8));
    return Array.from({ length: FONT_H }, (_, r) => (r >= FONT_H - fillRows ? '#####' : '.....'));
  }
  const li = LEFT_BLOCKS.indexOf(ch);
  if (li >= 0) {
    const fillCols = Math.max(1, Math.round(((li + 1) * FONT_W) / 7));
    const row = '#'.repeat(fillCols) + '.'.repeat(FONT_W - fillCols);
    return Array.from({ length: FONT_H }, () => row);
  }
  return null;
}

// Rows of a character's glyph (7 strings of 5), or null when unknown.
export function glyphRows(ch) {
  const c = String(ch ?? ' ');
  return GLYPHS[c] ?? GLYPHS[c.toUpperCase()] ?? GLYPHS[c.toLowerCase()] ?? blockGlyph(c);
}

// Stamp one character into a row-major 1-bit target at (x, y), scaled by an
// integer factor. Pixels outside the target (or the optional clip box) are
// dropped. Returns true if the character was known.
export function drawCharInto(target, tw, th, ch, x, y, scaleFactor = 1, clip = null) {
  const rows = glyphRows(ch);
  if (!rows) return false;
  const s = Math.max(1, Math.round(scaleFactor));
  for (let gy = 0; gy < FONT_H; gy += 1) {
    const row = rows[gy];
    for (let gx = 0; gx < FONT_W; gx += 1) {
      if (row[gx] !== '#') continue;
      for (let sy = 0; sy < s; sy += 1) {
        for (let sx = 0; sx < s; sx += 1) {
          const px = x + gx * s + sx;
          const py = y + gy * s + sy;
          if (px < 0 || px >= tw || py < 0 || py >= th) continue;
          if (clip && (px < clip.x0 || px > clip.x1 || py < clip.y0 || py > clip.y1)) continue;
          target[py * tw + px] = 1;
        }
      }
    }
  }
  return true;
}

// Stamp a string. align: left | center | right within `boxW` (0 = no box:
// anchor at x). When boxW > 0 it also clips horizontally. Returns the text's
// pixel width.
export function drawTextInto(target, tw, th, text, x, y, scaleFactor = 1, align = 'left', boxW = 0) {
  const s = Math.max(1, Math.round(scaleFactor));
  const str = String(text ?? '');
  const advance = FONT_ADVANCE * s;
  const textW = str.length > 0 ? str.length * advance - s : 0;
  let startX = x;
  if (boxW > 0) {
    if (align === 'center') startX = x + Math.round((boxW - textW) / 2);
    else if (align === 'right') startX = x + boxW - textW;
  }
  const clip = boxW > 0 ? { x0: x, x1: x + boxW - 1, y0: y, y1: y + FONT_H * s - 1 + s } : null;
  for (let i = 0; i < str.length; i += 1) {
    drawCharInto(target, tw, th, str[i], startX + i * advance, y, s, clip);
  }
  return textW;
}
