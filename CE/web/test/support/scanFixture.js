// Synthetic scans, for test/manualScan.test.js: a chart drawn as a picture of a page, then spoiled on
// purpose the ways a scanner or a phone spoils one (turned, noisy, faded, lit unevenly, blurred, at
// a lower resolution). The design's point (docs/design/tier-3-moonshots.md §1, Verification): a real
// photographed page is a smoke test, and only a picture made from a known chart is an answer key.

import { createRequire } from 'node:module';
import { grayFromRgba, grayImage, transformGray } from '../../src/CE_Application/utils/manualScan.js';

const require = createRequire(import.meta.url);
const { createCanvas } = require('@napi-rs/canvas');

/**
 * The face charts are set in: the system's sans-serif unless CE_SCAN_FONT names one. It differs by
 * machine (Liberation Sans on the Linux containers, Arial on Windows: the same widths, drawn
 * differently), and the recogniser reads each a little differently. A reading that fails only on CI
 * cannot be had here exactly; reading the same pages in other faces (CE_SCAN_FONT="DejaVu Sans",
 * "Inter", "FreeSans") finds the same kinds of failure.
 */
const FAMILY = process.env.CE_SCAN_FONT ? `"${process.env.CE_SCAN_FONT}", sans-serif` : 'sans-serif';

/**
 * A chart as a grey picture. `rows`: [{ cc, name, range, values }] under a header of CC#, Parameter,
 * Range and Values; `dpi` the resolution it is drawn at (text set at `pt` points); `title` above it.
 * Returns `{ gray, columns }`, the columns' x in pixels.
 */
export function drawChart(rows, { title = 'Control Change List', dpi = 300, pt = 10, header = true, width = 6.5 } = {}) {
  const px = (points) => (points * dpi) / 72;
  const lineHeight = px(pt * 1.6);
  const w = Math.round(width * dpi);
  const h = Math.round(px(pt * 4) + lineHeight * (rows.length + 3));
  const canvas = createCanvas(w, h);
  const g = canvas.getContext('2d');
  g.fillStyle = '#ffffff';
  g.fillRect(0, 0, w, h);
  g.fillStyle = '#111111';
  g.textBaseline = 'alphabetic';
  const columns = { cc: px(18), name: px(60), range: px(250), values: px(310) };
  let y = px(pt * 2.4);
  g.font = `bold ${px(pt * 1.5)}px ${FAMILY}`;
  g.fillText(title, columns.cc, y);
  y += lineHeight * 1.5;
  g.font = `${px(pt)}px ${FAMILY}`;
  if (header) {
    // `header`: true for a CC chart's, or the four column titles of another table.
    const titles = Array.isArray(header) ? header : ['CC#', 'Parameter', 'Range', 'Values'];
    g.font = `bold ${px(pt)}px ${FAMILY}`;
    titles.forEach((text, i) => { if (text) g.fillText(text, Object.values(columns)[i], y); });
    g.font = `${px(pt)}px ${FAMILY}`;
    y += lineHeight;
  }
  for (const row of rows) {
    g.fillText(String(row.cc), columns.cc, y);
    g.fillText(row.name, columns.name, y);
    if (row.range) g.fillText(row.range, columns.range, y);
    if (row.values) g.fillText(row.values, columns.values, y);
    y += lineHeight;
  }
  const rgba = g.getImageData(0, 0, w, h).data;
  return { gray: grayFromRgba(rgba, w, h), columns };
}

/**
 * A page set in columns, as a synth's MIDI sheet is: `columns` is a list of `{ x, stops, lines }`, in
 * points: each column's left edge, its tab stops from there, and its lines, each a list of cells (one
 * a stop) or one string. Returns `{ gray }`.
 */
export function drawColumns(columns, { dpi = 300, pt = 8, width = 8.3 } = {}) {
  const px = (points) => (points * dpi) / 72;
  const lineHeight = px(pt * 1.6);
  const w = Math.round(width * dpi);
  const h = Math.round(px(pt * 5) + lineHeight * Math.max(...columns.map((c) => c.lines.length)));
  const canvas = createCanvas(w, h);
  const g = canvas.getContext('2d');
  g.fillStyle = '#ffffff';
  g.fillRect(0, 0, w, h);
  g.fillStyle = '#111111';
  g.textBaseline = 'alphabetic';
  g.font = `${px(pt)}px ${FAMILY}`;
  for (const { x, stops, lines } of columns) {
    lines.forEach((line, i) => {
      for (const [k, text] of [line].flat().entries()) if (text) g.fillText(text, px(x + stops[k]), px(pt * 3) + i * lineHeight);
    });
  }
  return { gray: grayFromRgba(g.getImageData(0, 0, w, h).data, w, h) };
}

function random(seed) {
  let s = seed >>> 0 || 1;
  return () => {
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    return s / 4294967296;
  };
}

/**
 * Lines of text as a grey picture of a page, each set at the left as a manual sets prose and its
 * message diagrams. `bold`: the indexes of lines set bold (headings). Returns `{ gray }`.
 */
export function drawLines(lines, { dpi = 300, pt = 10, width = 6.5, bold = [] } = {}) {
  const px = (points) => (points * dpi) / 72;
  const lineHeight = px(pt * 1.7);
  const w = Math.round(width * dpi);
  const h = Math.round(px(pt * 4) + lineHeight * (lines.length + 1));
  const canvas = createCanvas(w, h);
  const g = canvas.getContext('2d');
  g.fillStyle = '#ffffff';
  g.fillRect(0, 0, w, h);
  g.fillStyle = '#111111';
  g.textBaseline = 'alphabetic';
  let y = px(pt * 2.4);
  lines.forEach((text, i) => {
    g.font = `${bold.includes(i) ? 'bold ' : ''}${px(pt)}px ${FAMILY}`;
    g.fillText(text, px(18), y);
    y += lineHeight;
  });
  const rgba = g.getImageData(0, 0, w, h).data;
  return { gray: grayFromRgba(rgba, w, h) };
}

/**
 * The picture spoiled: `rotate` degrees, `blur` (a box this many pixels across), `scale` (a lower
 * resolution, 0.5 halves it), `contrast` (ink this much of the way to the paper's shade, 1 untouched),
 * `paper` (the paper's grey), `light` (a shadow across the page, this dark at its darkest), and
 * `noise` (grain, this many levels either way). Seeded, so a test sees the same picture every run.
 * The shape of the paper first: `curl` (curlPage), `spine`, `fold`, `squeeze` (bookPage) and
 * `crease` (creased).
 */
export function spoil(gray, {
  rotate = 0, blur = 0, scale = 1, contrast = 1, paper = 255, light = 0, noise = 0, seed = 7, curl = 0,
  spine = 0, fold = null, squeeze = 0, crease = null,
} = {}) {
  let img = curl ? curlPage(gray, curl) : gray;
  if (spine || fold || squeeze) img = bookPage(img, { spine, fold, squeeze });
  if (crease) img = creased(img, crease);
  img = rotate || scale !== 1 ? transformGray(img, { degrees: rotate, scale }) : img;
  if (blur > 1) img = boxBlur(img, Math.round(blur));
  const out = grayImage(img.width, img.height, 0);
  const rand = random(seed);
  for (let y = 0; y < img.height; y += 1) {
    for (let x = 0; x < img.width; x += 1) {
      const v = img.data[y * img.width + x] / 255;
      // Ink fades toward the paper, the paper yellows, and a shadow falls from one corner.
      const ink = 1 - (1 - v) * contrast;
      const shade = 1 - light * ((x / img.width) * 0.6 + (y / img.height) * 0.4);
      let level = ink * paper * shade;
      if (noise) level += (rand() * 2 - 1) * noise;
      out.data[y * img.width + x] = level;
    }
  }
  return out;
}

/**
 * A page photographed open in a book: its lines bow, by nothing at the middle of the page and by
 * `amount` pixels at its sides, more toward the foot than the head, as a page curls off the spine.
 * The bow is the one a curled page shows to a camera above it; the sideways squeeze toward the spine
 * is left out.
 */
export function curlPage(img, amount) {
  const { width: w, height: h } = img;
  const out = grayImage(w, h, 255);
  for (let y = 0; y < h; y += 1) {
    const t = 0.4 + 0.6 * (y / h);
    for (let x = 0; x < w; x += 1) {
      const u = (x - w / 2) / (w / 2);
      // Lines bend down toward the sides: what is at (x, y) on the photograph was at y - shift.
      const sy = y - amount * u * u * t;
      const y0 = Math.floor(sy);
      const f = sy - y0;
      const a = y0 >= 0 && y0 < h ? img.data[y0 * w + x] : 255;
      const b = y0 + 1 >= 0 && y0 + 1 < h ? img.data[(y0 + 1) * w + x] : 255;
      out.data[y * w + x] = a * (1 - f) + b * f;
    }
  }
  return out;
}

/**
 * A page of a book photographed with its spine at the right: the paper falls away into the gutter,
 * so its lines drop by up to `spine` pixels over the right half, steeply at the end; a `fold`
 * (`{ at, drop }`: a fraction of the width, and pixels) is a sharp bend there, everything past it
 * dropping in a straight line to `drop` at the edge; and `squeeze` pulls what is near the spine in by
 * up to that many pixels, the paper seen ever more edge-on.
 */
export function bookPage(img, { spine = 0, fold = null, squeeze = 0 } = {}) {
  const { width: w, height: h } = img;
  const out = grayImage(w, h, 255);
  const sample = (sx, sy) => {
    const x0 = Math.floor(sx);
    const y0 = Math.floor(sy);
    if (x0 < 0 || y0 < 0 || x0 + 1 >= w || y0 + 1 >= h) return 255;
    const fx = sx - x0;
    const fy = sy - y0;
    const at = (x, y) => img.data[y * w + x];
    return (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) + (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
  };
  for (let y = 0; y < h; y += 1) {
    for (let x = 0; x < w; x += 1) {
      const t = x / w;
      let drop = 0;
      if (spine && t > 0.5) drop += spine * ((t - 0.5) / 0.5) ** 3;
      if (fold && t > fold.at) drop += fold.drop * (t - fold.at) / (1 - fold.at);
      // What is at x on the photograph was further toward the spine on the page.
      const sx = x + squeeze * t ** 3;
      out.data[y * w + x] = sample(sx, y - drop);
    }
  }
  return out;
}

/**
 * A crease across the page: a dark line `{ y, slope, dark, width }` (a fraction of the height where it
 * crosses the middle, its rise across the page as a fraction of the width, how dark at its darkest as
 * a fraction, and how wide in pixels) with a lighter edge beside it, as a fold flattened out again shows.
 */
export function creased(img, { y: at = 0.5, slope = 0, dark = 0.35, width = 6 } = {}) {
  const { width: w, height: h } = img;
  const out = grayImage(w, h, 255);
  for (let y = 0; y < h; y += 1) {
    for (let x = 0; x < w; x += 1) {
      const line = at * h + slope * (x - w / 2);
      const d = (y - line) / width;
      const shade = 1 - dark * Math.exp(-d * d) + dark * 0.4 * Math.exp(-((d - 1.5) ** 2));
      out.data[y * w + x] = Math.max(0, Math.min(255, img.data[y * w + x] * shade));
    }
  }
  return out;
}

function boxBlur(img, size) {
  const { width: w, height: h } = img;
  const r = Math.floor(size / 2);
  const pass = (src, dx, dy) => {
    const out = grayImage(w, h, 0);
    for (let y = 0; y < h; y += 1) {
      for (let x = 0; x < w; x += 1) {
        let sum = 0;
        let n = 0;
        for (let k = -r; k <= r; k += 1) {
          const sx = x + k * dx;
          const sy = y + k * dy;
          if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
          sum += src.data[sy * w + sx];
          n += 1;
        }
        out.data[y * w + x] = sum / n;
      }
    }
    return out;
  };
  return pass(pass(img, 1, 0), 0, 1);
}

/** A tesseract.js worker reading English from the package in node_modules: no network. */
export async function localOcrWorker() {
  const Tesseract = require('tesseract.js');
  const path = require('node:path');
  const langPath = path.dirname(require.resolve('@tesseract.js-data/eng/4.0.0_best_int/eng.traineddata.gz'));
  const worker = await Tesseract.createWorker('eng', Tesseract.OEM.LSTM_ONLY, { langPath, cacheMethod: 'none', gzip: true });
  return { worker, PSM: Tesseract.PSM };
}

/** A grey picture as the bytes of a PNG, as a phone or a scanner saves one. */
export function pngOf(gray) {
  const canvas = createCanvas(gray.width, gray.height);
  const g = canvas.getContext('2d');
  const rgba = g.createImageData(gray.width, gray.height);
  for (let i = 0; i < gray.data.length; i += 1) {
    rgba.data[i * 4] = rgba.data[i * 4 + 1] = rgba.data[i * 4 + 2] = gray.data[i];
    rgba.data[i * 4 + 3] = 255;
  }
  g.putImageData(rgba, 0, 0);
  return canvas.toBuffer('image/png');
}
