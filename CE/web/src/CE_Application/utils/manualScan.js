// manualScan.js — S2 of reading a device profile out of its maker's manual: the pages that are only a
// picture (docs/design/tier-3-moonshots.md §1, "When the manual is a photograph").
//
// A scan or a photograph of a page is conditioned, read by an OCR engine word by word, and handed to
// S1 (manualImport.js) as the same lines of cells a text PDF gives, so the chart is understood by the
// same reader and reviewed on the same screen. What is new here is the picture, and what a picture
// can get wrong.
//
//   conditionScan(gray)             the page made readable: straightened, its text brought to the size
//                                    the recogniser reads best, and its ink separated from the paper
//   readScannedPage(gray, engine)   { lines, width, height, image, angle, scale, curl, words }: the page as S1's lines
//   scanNotes(rows, pages)          what the reading of a picture knew about each row, said in its notes
//   tesseractEngine(worker, psm)    the engine, over a tesseract.js worker (Node's or the browser's)
//
// The conditioning, in the order that matters:
//   1. Ink from paper by Sauvola's threshold, a local one: old paper yellows unevenly and a phone puts a
//      shadow across the page, and one threshold for a whole page loses one side of it.
//   2. The skew, from the bottoms of the characters: turned the right way, a page's baselines pile up
//      into sharp rows. A crooked page read as it is gives lines that drift from one row to the next.
//   3. The size: characters made about as tall as they are at 300 dpi, which is what the recogniser was
//      trained on. A photograph's text may be any size.
//   4. A curled page (a phone photograph of an open book) flattened: its lines bow, and a bowed row
//      read as it is comes apart, or worse, takes its number from the row beside it. The bow is
//      measured from the characters themselves (measureCurl): along a run of letters their bottoms
//      should lie level, so one smooth shift of the page up and down that levels every run at once
//      is fitted to all of them, and undone. A page that is not curled is left exactly as it was.
//      The same fit takes a page falling into a book's spine and a page folded, whose bend is sharp.
//      A bow slopes rows as a turn does, so the page's real turn is read from its columns, which a bow
//      leaves standing (measureLean), and the lean a mistaken turn left is sheared out.
//   5. Creases: a fold's shadow struck across the print is divided out along the rows (evenPaper), and
//      what is left of a line, a thin crease or a table's rule, taken out where it is not a letter's
//      stroke (removeLines). Only on a page where a line is found.
//   6. Specks the size of dust are taken out; they read as full stops and quotes.
//
// And what a picture gets wrong, which is mostly numbers. A recogniser reads words by what words look
// like, and "9" in a column of numbers comes back as "©" and "0" as "O". So every word that looks like
// a number is read a second time, alone and as digits only: where both readings agree it stands, where
// the second puts right a first that was no number at all it stands with a note, and where they
// disagree it is not used, and the row says so. A controller number from a picture is never guessed.
// Names are left as read: a misread name is plain to see beside the page, and the rows whose words the
// recogniser was unsure of say which.

import { linesFromRuns } from './manualImport.js';

/** Image files the importer opens as pages. */
export const SCAN_EXTENSIONS = ['.png', '.jpg', '.jpeg', '.webp', '.bmp', '.gif'];

/** What the conditioning brings a character's median height to, in pixels: ten-point text at 300 dpi. */
const TARGET_GLYPH = 30;
/** A page read from a picture is measured in pixels of text at about 300 dpi: 300/72 to a point. */
const PIXELS_PER_POINT = 300 / 72;
/** Below this the recogniser was unsure of a word, and the row says so. */
export const WORD_UNSURE = 70;
/** Below this the row starts unticked: a name this doubtful is worth a look before it is used. */
export const WORD_DOUBTFUL = 45;
/** A second reading of a number is taken over the first only at this confidence or above. */
const DIGITS_SURE = 75;
// How sure the hex reading of an address must be, besides agreeing with the first: right readings of a
// drawn address map came back at 72 to 95 (see tesseractEngine).
const HEX_SURE = 70;
// How sure the second reading of a message diagram's byte must be, besides agreeing with the first:
// right readings of a byte with a letter in it came back at 41 to 96 on drawn diagram pages (2026-12-18);
// the wrong ones seen there all disagreed with the first reading.
const BYTE_SURE = 40;

// --- Images ---------------------------------------------------------------------------------------

/** A grey image, `{ width, height, data }`, one byte a pixel, 0 black. */
export function grayImage(width, height, fill = 255) {
  const data = new Uint8ClampedArray(width * height);
  if (fill) data.fill(fill);
  return { width, height, data };
}

/** RGBA pixels (a canvas's) as grey, by luminance; transparent counts as paper. */
export function grayFromRgba(rgba, width, height) {
  const out = grayImage(width, height, 0);
  for (let i = 0, j = 0; i < out.data.length; i += 1, j += 4) {
    const a = rgba[j + 3] / 255;
    const y = 0.299 * rgba[j] + 0.587 * rgba[j + 1] + 0.114 * rgba[j + 2];
    out.data[i] = y * a + 255 * (1 - a);
  }
  return out;
}

/**
 * The image turned by `degrees` (clockwise on the page, y down) about its centre and scaled by `scale`,
 * the corners the turn uncovers filled with `fill`: the page's own paper, or they would be a hard edge
 * of white the threshold reads as a band of ink.
 */
export function transformGray(img, { degrees = 0, scale = 1, fill = 255 } = {}) {
  const { width: w, height: h, data } = img;
  const t = (degrees * Math.PI) / 180;
  const cos = Math.cos(t);
  const sin = Math.sin(t);
  // The whole of the turned page stays in the picture: the box grows by what the turn adds.
  const ow = Math.max(1, Math.round((Math.abs(w * cos) + Math.abs(h * sin)) * scale));
  const oh = Math.max(1, Math.round((Math.abs(w * sin) + Math.abs(h * cos)) * scale));
  const out = grayImage(ow, oh, fill);
  const cx = w / 2;
  const cy = h / 2;
  const ox = ow / 2;
  const oy = oh / 2;
  for (let y = 0; y < oh; y += 1) {
    const dy = (y + 0.5 - oy) / scale;
    for (let x = 0; x < ow; x += 1) {
      const dx = (x + 0.5 - ox) / scale;
      // Where this pixel came from: the inverse turn.
      const sx = dx * cos + dy * sin + cx - 0.5;
      const sy = -dx * sin + dy * cos + cy - 0.5;
      const x0 = Math.floor(sx);
      const y0 = Math.floor(sy);
      if (x0 < -1 || y0 < -1 || x0 >= w || y0 >= h) continue;
      const fx = sx - x0;
      const fy = sy - y0;
      const at = (px, py) => (px < 0 || py < 0 || px >= w || py >= h ? fill : data[py * w + px]);
      const top = at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx;
      const bottom = at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx;
      out.data[y * ow + x] = top * (1 - fy) + bottom * fy;
    }
  }
  return out;
}

/** A smaller copy, no wider than `maxWidth`, for showing (box-averaged). */
export function shrinkGray(img, maxWidth) {
  if (img.width <= maxWidth) return img;
  const f = img.width / maxWidth;
  const ow = maxWidth;
  const oh = Math.max(1, Math.round(img.height / f));
  const out = grayImage(ow, oh, 0);
  for (let y = 0; y < oh; y += 1) {
    const y0 = Math.floor(y * f);
    const y1 = Math.min(img.height, Math.max(y0 + 1, Math.floor((y + 1) * f)));
    for (let x = 0; x < ow; x += 1) {
      const x0 = Math.floor(x * f);
      const x1 = Math.min(img.width, Math.max(x0 + 1, Math.floor((x + 1) * f)));
      let sum = 0;
      for (let yy = y0; yy < y1; yy += 1) for (let xx = x0; xx < x1; xx += 1) sum += img.data[yy * img.width + xx];
      out.data[y * ow + x] = sum / ((y1 - y0) * (x1 - x0));
    }
  }
  return out;
}

/**
 * Ink and paper by Sauvola's threshold: a pixel is ink where it is darker than its neighbourhood's mean
 * by enough, given how much the neighbourhood varies. Paper stays paper under a shadow or a stain, as
 * long as the stain is smoother than the print. 0 ink, 255 paper. Column sums slide down the page, so
 * it needs memory for a row rather than for the page.
 */
export function sauvola(img, { radius = 15, k = 0.3, range = 128 } = {}) {
  const { width: w, height: h, data } = img;
  const out = grayImage(w, h, 255);
  const colSum = new Float64Array(w);
  const colSq = new Float64Array(w);
  const addRow = (y, sign) => {
    if (y < 0 || y >= h) return;
    const base = y * w;
    for (let x = 0; x < w; x += 1) {
      const v = data[base + x];
      colSum[x] += sign * v;
      colSq[x] += sign * v * v;
    }
  };
  for (let y = 0; y < radius; y += 1) addRow(y, 1);
  for (let y = 0; y < h; y += 1) {
    addRow(y + radius, 1);
    addRow(y - radius - 1, -1);
    const rows = Math.min(h - 1, y + radius) - Math.max(0, y - radius) + 1;
    let sum = 0;
    let sq = 0;
    for (let x = 0; x < Math.min(w, radius); x += 1) { sum += colSum[x]; sq += colSq[x]; }
    for (let x = 0; x < w; x += 1) {
      if (x + radius < w) { sum += colSum[x + radius]; sq += colSq[x + radius]; }
      if (x - radius - 1 >= 0) { sum -= colSum[x - radius - 1]; sq -= colSq[x - radius - 1]; }
      const n = rows * (Math.min(w - 1, x + radius) - Math.max(0, x - radius) + 1);
      const mean = sum / n;
      const sd = Math.sqrt(Math.max(0, sq / n - mean * mean));
      const threshold = mean * (1 + k * (sd / range - 1));
      if (data[y * w + x] < threshold) out.data[y * w + x] = 0;
    }
  }
  return out;
}

/**
 * The blobs of ink in a black-and-white image: `{ x0, y0, x1, y1, area }` for each run of touching ink
 * (eight ways). `dropBelow` paints blobs smaller than that many pixels back to paper as it goes.
 */
export function inkBlobs(bin, { dropBelow = 0 } = {}) {
  const { width: w, height: h, data } = bin;
  const seen = new Uint8Array(w * h);
  const stack = new Int32Array(w * h);
  const blobs = [];
  const members = [];
  for (let start = 0; start < w * h; start += 1) {
    if (data[start] !== 0 || seen[start]) continue;
    let top = 0;
    stack[top++] = start;
    seen[start] = 1;
    let x0 = w;
    let y0 = h;
    let x1 = -1;
    let y1 = -1;
    members.length = 0;
    while (top) {
      const p = stack[--top];
      members.push(p);
      const px = p % w;
      const py = (p - px) / w;
      if (px < x0) x0 = px;
      if (px > x1) x1 = px;
      if (py < y0) y0 = py;
      if (py > y1) y1 = py;
      for (let dy = -1; dy <= 1; dy += 1) {
        const ny = py + dy;
        if (ny < 0 || ny >= h) continue;
        for (let dx = -1; dx <= 1; dx += 1) {
          const nx = px + dx;
          if (nx < 0 || nx >= w) continue;
          const q = ny * w + nx;
          if (data[q] === 0 && !seen[q]) { seen[q] = 1; stack[top++] = q; }
        }
      }
    }
    if (members.length < dropBelow) {
      for (const p of members) data[p] = 255;
      continue;
    }
    blobs.push({ x0, y0, x1, y1, area: members.length });
  }
  return blobs;
}

/** The blobs that are the size and shape of a character, not a rule, a picture or a speck. */
function glyphBlobs(blobs) {
  return blobs.filter((b) => {
    const bw = b.x1 - b.x0 + 1;
    const bh = b.y1 - b.y0 + 1;
    return bh >= 4 && bh <= 300 && bw <= bh * 3 && bw >= 1 && b.area >= 6;
  });
}

function median(values) {
  if (!values.length) return 0;
  const sorted = [...values].sort((p, q) => p - q);
  return sorted[Math.floor(sorted.length / 2)];
}

/**
 * How far the page's text is turned, in degrees (clockwise, y down), from the bottoms of its
 * characters: projected across the page at the right angle they fall into a few sharp rows. Searched
 * over ±8 degrees, coarse then fine. 0 where there is too little text to tell.
 */
export function measureSkew(blobs) {
  const glyphs = glyphBlobs(blobs);
  if (glyphs.length < 20) return 0;
  const size = median(glyphs.map((b) => b.y1 - b.y0 + 1));
  const bin = Math.max(1, size / 6);
  const points = glyphs.map((b) => [(b.x0 + b.x1) / 2, b.y1]);
  const score = (degrees) => {
    const t = (degrees * Math.PI) / 180;
    const sin = Math.sin(t);
    const cos = Math.cos(t);
    const counts = new Map();
    for (const [x, y] of points) {
      // Where the point lands, measured down the page as it would be once turned back by `degrees`.
      const key = Math.round((y * cos - x * sin) / bin);
      counts.set(key, (counts.get(key) ?? 0) + 1);
    }
    let sum = 0;
    for (const c of counts.values()) sum += c * c;
    return sum;
  };
  let best = 0;
  let bestScore = -1;
  for (let d = -8; d <= 8.0001; d += 0.25) {
    const s = score(d);
    if (s > bestScore) { bestScore = s; best = d; }
  }
  const coarse = best;
  for (let d = coarse - 0.25; d <= coarse + 0.25001; d += 0.025) {
    const s = score(d);
    if (s > bestScore) { bestScore = s; best = d; }
  }
  return Math.round(best * 100) / 100;
}

// --- Page curl ---------------------------------------------------------------------------------------

/** The bow's terms: across the page to the 1st, 2nd and 3rd power, each scaled by 1, v and v² down it. */
const CURL_TERMS = [[1, 0], [2, 0], [3, 0], [1, 1], [2, 1], [3, 1], [1, 2], [2, 2], [3, 2]];
/** How much bow is worth undoing, as a share of a character's height: less reads well as it is. */
const CURL_WORTH = 0.2;
/**
 * How far apart two characters may be and still be read as one run, for the bow, in characters' heights.
 * Far enough to cross a table's gap between cells: the cells of a row share a baseline, and a cell
 * alone is a few letters, too short to show much of the bow (at 1.5, a page bowed 40 pixels went
 * unflattened).
 */
const CURL_REACH = 8;

function curlTerms(u, v) {
  return CURL_TERMS.map(([p, q]) => (u ** p) * (v ** q));
}

/** Solve a small symmetric system, Gaussian elimination with partial pivoting. Null if singular. */
function solve(a, b) {
  const n = b.length;
  const m = a.map((row, i) => [...row, b[i]]);
  for (let c = 0; c < n; c += 1) {
    let pivot = c;
    for (let r = c + 1; r < n; r += 1) if (Math.abs(m[r][c]) > Math.abs(m[pivot][c])) pivot = r;
    if (Math.abs(m[pivot][c]) < 1e-12) return null;
    [m[c], m[pivot]] = [m[pivot], m[c]];
    for (let r = 0; r < n; r += 1) {
      if (r === c) continue;
      const f = m[r][c] / m[c][c];
      for (let k = c; k <= n; k += 1) m[r][k] -= f * m[c][k];
    }
  }
  return m.map((row, i) => row[n] / row[i]);
}

/**
 * Runs of characters side by side on one line: each a list of glyph blobs, left to right. A blob
 * joins the run whose last character it follows closely, beside it and level with it; a table's
 * cells are runs of their own, which is all the fit needs.
 */
function letterRuns(glyphs, size, reach = 1.5) {
  const runs = [];
  for (const g of [...glyphs].sort((a, b) => a.x0 - b.x0)) {
    let best = null;
    let bestDy = Infinity;
    for (const run of runs) {
      const last = run.at(-1);
      const gap = g.x0 - last.x1;
      if (gap < -0.3 * size || gap > reach * size) continue;
      const dy = Math.abs((g.y0 + g.y1) / 2 - (last.y0 + last.y1) / 2);
      if (dy <= 0.45 * size && dy < bestDy) { best = run; bestDy = dy; }
    }
    if (best) best.push(g);
    else runs.push([g]);
  }
  return runs.filter((run) => run.length >= 4);
}

/**
 * How the page bows: `{ amount, coef, size }`, the shift down the page at (x, y) being
 * `curlShift(coef, x, y, width, height)`, nothing at the page's middle column. `amount` is the
 * largest shift anywhere, in pixels, 0 where there is too little text to tell or the bow is
 * within CURL_WORTH of a character's height, or where the fit does not level the runs much more than
 * they already are (`measured` then says how much bow it found).
 */
export function measureCurl(blobs, width, height) {
  const all = glyphBlobs(blobs);
  const size = median(all.map((b) => b.y1 - b.y0 + 1));
  const none = { amount: 0, coef: null, size };
  if (!size || all.length < 40) return none;
  const glyphs = all.filter((b) => {
    const bh = b.y1 - b.y0 + 1;
    return bh >= size * 0.5 && bh <= size * 1.6;
  });
  const runs = letterRuns(glyphs, size, CURL_REACH);
  // Each point: its run, where it is, and its bottom. The run's own level is not known and is taken
  // out by measuring every bottom from its run's mean: what is left is the bow and the descenders.
  let points = runs.flatMap((run, r) => run.map((g) => ({
    run: r, u: ((g.x0 + g.x1) / 2 - width / 2) / (width / 2), v: (g.y0 + g.y1) / 2 / height, y: g.y1,
  })));
  if (points.length < 40) return none;
  const n = CURL_TERMS.length;
  let coef = null;
  let before = 0;
  let after = 0;
  for (let pass = 0; pass < 3; pass += 1) {
    const byRun = new Map();
    for (const p of points) {
      const t = curlTerms(p.u, p.v);
      const acc = byRun.get(p.run) ?? { count: 0, y: 0, t: new Array(n).fill(0) };
      acc.count += 1;
      acc.y += p.y;
      for (let i = 0; i < n; i += 1) acc.t[i] += t[i];
      byRun.set(p.run, acc);
    }
    const ata = Array.from({ length: n }, () => new Array(n).fill(0));
    const atb = new Array(n).fill(0);
    const rows = points.map((p) => {
      const acc = byRun.get(p.run);
      const t = curlTerms(p.u, p.v).map((x, i) => x - acc.t[i] / acc.count);
      return { p, t, y: p.y - acc.y / acc.count };
    });
    for (const { t, y } of rows) {
      for (let i = 0; i < n; i += 1) {
        atb[i] += t[i] * y;
        for (let j = 0; j < n; j += 1) ata[i][j] += t[i] * t[j];
      }
    }
    // A touch of ridge: a page of short runs says little about the far corners, and a cubic left free
    // there flings them.
    for (let i = 0; i < n; i += 1) ata[i][i] += points.length * 1e-4;
    coef = solve(ata, atb);
    if (!coef) return none;
    const residual = rows.map(({ t, y }) => y - t.reduce((sum, x, i) => sum + x * coef[i], 0));
    before = Math.sqrt(rows.reduce((sum, { y }) => sum + y * y, 0) / rows.length);
    after = Math.sqrt(residual.reduce((sum, r) => sum + r * r, 0) / rows.length);
    // Descenders and stray marks are what sits far off the fit: drop them and fit again.
    const keep = rows.filter((_, i) => Math.abs(residual[i]) <= Math.max(0.25 * size, 2 * after));
    if (keep.length === rows.length || keep.length < 40) break;
    points = keep.map(({ p }) => p);
  }
  let amount = 0;
  for (let gy = 0; gy <= 10; gy += 1) {
    for (let gx = 0; gx <= 20; gx += 1) {
      amount = Math.max(amount, Math.abs(curlShift(coef, (gx / 20) * width, (gy / 10) * height, width, height)));
    }
  }
  if (amount < CURL_WORTH * size || after > before * 0.7) return { ...none, measured: amount };
  return { amount: Math.round(amount), coef, size };
}

/**
 * How far a page's columns lean: `x` moves by `lean` pixels for every pixel down. Cells of a table start
 * (and numbers end) at one x down the page, so the lean is the one that, taken off, stacks the starts
 * of the most runs of letters into the fewest places. 0 where there are too few runs to say.
 */
export function measureLean(blobs) {
  const all = glyphBlobs(blobs);
  const size = median(all.map((b) => b.y1 - b.y0 + 1));
  if (!size) return 0;
  const glyphs = all.filter((b) => {
    const bh = b.y1 - b.y0 + 1;
    return bh >= size * 0.5 && bh <= size * 1.6;
  });
  const runs = letterRuns(glyphs, size);
  if (runs.length < 6) return 0;
  const edges = runs.flatMap((run) => {
    const y = run.reduce((sum, g) => sum + (g.y0 + g.y1) / 2, 0) / run.length;
    return [{ x: run[0].x0, y }, { x: run.at(-1).x1, y }];
  });
  const bin = Math.max(2, size * 0.4);
  const sharpness = (lean) => {
    const counts = new Map();
    for (const e of edges) {
      const k = Math.round((e.x - lean * e.y) / bin);
      counts.set(k, (counts.get(k) ?? 0) + 1);
    }
    let sum = 0;
    for (const c of counts.values()) sum += c * c;
    return sum;
  };
  let best = 0;
  let bestScore = sharpness(0);
  for (let lean = -0.2; lean <= 0.2; lean += 0.0005) {
    const score = sharpness(lean);
    if (score > bestScore) { best = lean; bestScore = score; }
  }
  return Math.round(best * 10000) / 10000;
}

/** The page with its columns stood up: every row moved sideways by `lean` pixels a pixel down. */
export function shearRows(img, lean, { fill = 255 } = {}) {
  if (!lean) return img;
  const { width: w, height: h, data } = img;
  const out = grayImage(w, h, fill);
  for (let y = 0; y < h; y += 1) {
    // Whole pixels, as flattenCurl moves them.
    const dx = Math.round(lean * (y - h / 2));
    for (let x = 0; x < w; x += 1) {
      const sx = x + dx;
      if (sx < 0 || sx >= w) continue;
      out.data[y * w + x] = data[y * w + sx];
    }
  }
  return out;
}

/**
 * Long straight strokes taken out of a black-and-white page (ink 0, paper 255): a crease's shadow
 * across the print, and a table's rules with it. A line is a run of ink along a row longer than
 * `reach` pixels, far longer than any letter's; a character the line runs through keeps its ink where
 * one of its strokes crosses (ink just above the line and just below it), and loses the rest of the
 * line. A rule is no loss: the importer finds columns from where the words are. Returns a copy, and
 * how many pixels it took out; the page as it was, and 0, where what looked like lines was mostly
 * letters.
 */
export function removeLines(ink, { reach = 2 * TARGET_GLYPH } = {}) {
  const { width: w, height: h, data } = ink;
  const line = new Uint8Array(w * h);
  let found = 0;
  for (let y = 0; y < h; y += 1) {
    let x = 0;
    while (x < w) {
      if (data[y * w + x] !== 0) { x += 1; continue; }
      let end = x;
      while (end < w && data[y * w + end] === 0) end += 1;
      if (end - x >= reach) {
        for (let i = x; i < end; i += 1) line[y * w + i] = 1;
        found += end - x;
      }
      x = end;
    }
  }
  if (!found) return { ink, removed: 0 };
  const out = grayImage(w, h, 255);
  out.data.set(data);
  let removed = 0;
  for (let x = 0; x < w; x += 1) {
    let y = 0;
    while (y < h) {
      if (!line[y * w + x]) { y += 1; continue; }
      let end = y;
      while (end < h && line[end * w + x]) end += 1;
      // A stroke crossing the line: ink on both sides of it. Then it is the letter's.
      const above = y > 0 && data[(y - 1) * w + x] === 0;
      const below = end < h && data[end * w + x] === 0;
      if (!(above && below)) {
        for (let i = y; i < end; i += 1) out.data[i * w + x] = 255;
        removed += end - y;
      }
      y = end;
    }
  }
  // A line is paper on both sides nearly everywhere along it: a crease or a rule loses nearly all of
  // what was marked (95 to 99 per cent, measured). Long runs that are mostly letters are print run
  // together, a blurred fax's words, and are left as they were (16 per cent would have gone, all of it
  // out of letters).
  if (removed < found * 0.6) return { ink, removed: 0 };
  return { ink: out, removed };
}

/** A running max or min along rows (dx 1) or columns, `r` pixels either side. */
function runningExtreme(img, r, dx, max) {
  const { width: w, height: h, data } = img;
  const out = grayImage(w, h, 0);
  const lines = dx ? h : w;
  const length = dx ? w : h;
  const at = dx ? (line, i) => line * w + i : (line, i) => i * w + line;
  const values = new Float32Array(length);
  // A monotonic queue: each pixel in and out once.
  const queue = new Int32Array(length);
  for (let line = 0; line < lines; line += 1) {
    for (let i = 0; i < length; i += 1) values[i] = data[at(line, i)];
    let head = 0;
    let tail = 0;
    let next = 0;
    for (let i = 0; i < length; i += 1) {
      for (; next < Math.min(length, i + r + 1); next += 1) {
        while (tail > head && (max ? values[queue[tail - 1]] <= values[next] : values[queue[tail - 1]] >= values[next])) tail -= 1;
        queue[tail++] = next;
      }
      while (queue[head] < i - r) head += 1;
      out.data[at(line, i)] = values[queue[head]];
    }
  }
  return out;
}

/**
 * The page's paper made even along its rows: each pixel divided by the paper beside it on its row,
 * found by closing the row (the lightest within `r` either side, then the darkest of those). Along a
 * row there is paper between letters within a character's height either way, so the print goes; a
 * crease's shadow, which runs across the page and changes only down it, stays in the paper found, and
 * is divided out of letters and paper alike. Thresholded as it was, a crease twenty pixels across took
 * the top half of every letter it crossed; closed in both directions, the closing filled the crease in
 * with the paper above and below it and never saw it. A table's rules go the same way, which is no loss.
 */
export function evenPaper(img, { r = Math.round(TARGET_GLYPH / 2) } = {}) {
  const closed = runningExtreme(runningExtreme(img, r, 1, true), r, 1, false);
  const paper = paperShade(img);
  const out = grayImage(img.width, img.height, 0);
  for (let i = 0; i < img.data.length; i += 1) {
    const bg = Math.max(1, closed.data[i]);
    out.data[i] = Math.min(255, (img.data[i] / bg) * paper);
  }
  return out;
}

/** The bow's shift down the page at (x, y), in pixels. */
export function curlShift(coef, x, y, width, height) {
  if (!coef) return 0;
  const t = curlTerms((x - width / 2) / (width / 2), y / height);
  return t.reduce((sum, value, i) => sum + value * coef[i], 0);
}

/**
 * The page with its bow undone: every column moved up or down so the lines run level, and as much
 * paper added above and below as the bow moved anything, so nothing near the edge is cut off.
 */
export function flattenCurl(img, curl, { fill = 255 } = {}) {
  if (!curl?.coef || !curl.amount) return img;
  const { width: w, height: h, data } = img;
  const pad = Math.ceil(curl.amount) + 2;
  const out = grayImage(w, h + 2 * pad, fill);
  for (let x = 0; x < w; x += 1) {
    for (let oy = 0; oy < h + 2 * pad; oy += 1) {
      const y = oy - pad;
      // Where the level line at y was on the photograph: y plus the bow there, found by stepping onto it.
      let sy = y + curlShift(curl.coef, x, y, w, h);
      sy = y + curlShift(curl.coef, x, sy, w, h);
      // Whole pixels: a column moved by a fraction is a column blurred, and a bow is a few pixels a
      // character at most, so the steps rounding leaves are under half a pixel. Blurred, a page bowed
      // into the spine read "CC#" as "CCit" on the half of it that had not moved at all.
      const y0 = Math.round(sy);
      if (y0 < 0 || y0 >= h) continue;
      out.data[oy * w + x] = data[y0 * w + x];
    }
  }
  return out;
}

/** How much a page's print wants enlarging for its characters to be TARGET_GLYPH tall; 1 where it has none. */
export function printScale(gray) {
  const glyph = median(glyphBlobs(inkBlobs(sauvola(smoothGray(gray), { radius: 25, k: SAUVOLA_K }))).filter((b) => b.y1 - b.y0 >= 5).map((b) => b.y1 - b.y0 + 1));
  return glyph ? TARGET_GLYPH / glyph : 1;
}

/**
 * The page made readable: `{ ink, gray, angle, scale, curl, blobs }`. `ink` is black and white, straightened
 * and sized, with dust taken out: what the recogniser reads. `gray` is the same page before its ink was
 * separated: what the review screen shows, so the two line up pixel for pixel. `angle` is the turn it
 * was given and `scale` the size, both for the record; `curl` the most its flattening moved any of it,
 * in pixels, 0 where the page lay flat. On a curled page `angle` is the turn its columns say, which
 * its rows cannot: a bow slopes them as a turn does; `blobs` the marks of ink on `ink`.
 */
export function conditionScan(gray) {
  // Grain first: a scanner's noise and a photograph's are finer than any stroke, and left in they
  // break faint strokes apart at the threshold and scatter specks between them.
  const soft = smoothGray(gray);
  // A first look, to measure: the ink's blobs give the text's size and its skew.
  const blobs = inkBlobs(sauvola(soft, { radius: 25, k: SAUVOLA_K }));
  const glyph = median(glyphBlobs(blobs).filter((b) => b.y1 - b.y0 >= 5).map((b) => b.y1 - b.y0 + 1));
  let scale = glyph ? TARGET_GLYPH / glyph : 1;
  // Near enough is left alone: every resampling softens the print a little.
  if (scale > 0.75 && scale < 1.25) scale = 1;
  scale = Math.min(4, Math.max(0.4, scale));
  const skew = measureSkew(blobs);
  const angle = Math.abs(skew) >= 0.1 ? -skew : 0;
  let shaped = angle || scale !== 1 ? transformGray(soft, { degrees: angle, scale, fill: paperShade(soft) }) : soft;
  let ink = sauvola(shaped, { radius: TARGET_GLYPH, k: SAUVOLA_K });
  // Dust: blobs a good deal smaller than a full stop at this size. What is left is the page's ink.
  const dust = Math.round((TARGET_GLYPH / 10) ** 2);
  let marks = inkBlobs(ink, { dropBelow: dust });
  // Curl, measured on the page once it is straightened and sized, so the bow is all that is left to fit.
  const curl = measureCurl(marks, ink.width, ink.height);
  let turned = angle;
  if (curl.amount) {
    shaped = flattenCurl(shaped, curl, { fill: paperShade(shaped) });
    ink = sauvola(shaped, { radius: TARGET_GLYPH, k: SAUVOLA_K });
    marks = inkBlobs(ink, { dropBelow: dust });
    // The flattening only moves the page up and down, so it levels a turn's rows but not its columns:
    // a bow taken for a turn leaves the columns leaning by what was turned too far. The lean is that
    // error, and the page's real turn is what was turned less it.
    const lean = measureLean(marks);
    if (Math.abs(lean) >= 0.002) {
      shaped = shearRows(shaped, lean, { fill: paperShade(shaped) });
      ink = sauvola(shaped, { radius: TARGET_GLYPH, k: SAUVOLA_K });
      marks = inkBlobs(ink, { dropBelow: dust });
      turned = angle + (Math.atan(lean) * 180) / Math.PI;
    }
    turned = Math.abs(turned) < 0.1 ? 0 : Math.round(turned * 100) / 100;
  }
  // Last, the creases: their shadows taken off the paper (evenPaper), and what is left of a line, a
  // thin crease or a table's rule, taken out (removeLines). Measured above with them in, which does no
  // harm (a rule is level where the print is), and taken out of what the recogniser reads only.
  // Only where a line was found: a page with none is read as it was.
  if (removeLines(ink).removed) {
    ink = removeLines(sauvola(evenPaper(shaped), { radius: TARGET_GLYPH, k: SAUVOLA_K })).ink;
    marks = inkBlobs(ink, { dropBelow: dust });
  }
  return { ink, gray: shaped, angle: turned, scale, curl: curl.amount, blobs: marks };
}

/** Sauvola's k: how far below its neighbourhood a pixel must be to be ink. Low, for faded print. */
const SAUVOLA_K = 0.15;

/** The paper's shade: the grey that most of a page is, which on a page of print is its lighter end. */
export function paperShade(img) {
  const counts = new Uint32Array(256);
  const step = Math.max(1, Math.floor(img.data.length / 200000));
  let n = 0;
  for (let i = 0; i < img.data.length; i += step) { counts[img.data[i]] += 1; n += 1; }
  let seen = 0;
  for (let v = 0; v < 256; v += 1) {
    seen += counts[v];
    if (seen >= n * 0.8) return v;
  }
  return 255;
}

/** How many times an enlarged scan is smoothed, to take its pixels' stairs off. */
const STAIRS = 2;

/** Each pixel the mean of the nine round it. */
export function smoothGray(img) {
  const { width: w, height: h, data } = img;
  const across = new Float32Array(w * h);
  for (let y = 0; y < h; y += 1) {
    const row = y * w;
    for (let x = 0; x < w; x += 1) {
      const l = x > 0 ? data[row + x - 1] : data[row + x];
      const r = x < w - 1 ? data[row + x + 1] : data[row + x];
      across[row + x] = (l + data[row + x] + r) / 3;
    }
  }
  const out = grayImage(w, h, 0);
  for (let y = 0; y < h; y += 1) {
    const up = (y > 0 ? y - 1 : y) * w;
    const down = (y < h - 1 ? y + 1 : y) * w;
    for (let x = 0; x < w; x += 1) out.data[y * w + x] = (across[up + x] + across[y * w + x] + across[down + x]) / 3;
  }
  return out;
}

/**
 * The page as the recogniser reads it best: the grey of the print, its soft edges with it, on white
 * paper. `ink` says where the print is and the page's own grey is kept within `reach` pixels of it, made
 * to run from white to black; everything else (grain, a shadow, a rule taken out of the ink) is paper.
 * Read in black and white alone, a real scan at 200 dpi (Roland's D-50, 2026-12-19) lost digits its
 * edges tell apart; read as grey alone, a spoiled page reads its grain and shadows too.
 */
export function printOf(ink, gray, { reach = 2 } = {}) {
  const { width: w, height: h } = ink;
  // Near the ink: the darkest of it within reach, along the rows and then down the columns.
  const near = runningExtreme(runningExtreme(ink, reach, 1, false), reach, 0, false);
  let dark = 0;
  let n = 0;
  for (let i = 0; i < ink.data.length; i += 1) if (ink.data[i] === 0) { dark += gray.data[i]; n += 1; }
  dark = n ? dark / n : 0;
  const paper = Math.max(dark + 1, paperShade(gray));
  const out = grayImage(w, h, 255);
  for (let i = 0; i < out.data.length; i += 1) {
    if (near.data[i] !== 0) continue;
    const v = ((gray.data[i] - dark) / (paper - dark)) * 255;
    // Ink is never lighter than its edge: under a shadow's end the sum could wash a thin stroke out.
    out.data[i] = Math.max(0, Math.min(ink.data[i] === 0 ? 120 : 255, v));
  }
  return out;
}

/**
 * The pieces a page is recognised in, `[x0, y0, x1, y1]` each: a page set in two columns is read a
 * column at a time, since the recogniser given both at once takes a row of each for one line, whose
 * baselines differ, and misreads both. The gutter is an upright strip near the middle that no mark
 * crosses, wide enough not to be the space between two words. A line set across both columns (a title)
 * is a piece of its own. One piece, the whole page, where there is no such strip. Where the words are
 * is all that is taken from a piece: what is a column and what is a table's gap is decided from them.
 */
export function readingPieces(blobs, width, height) {
  const whole = [[0, 0, width, height]];
  const glyphs = glyphBlobs(blobs).filter((b) => b.y1 - b.y0 + 1 >= TARGET_GLYPH * 0.4 && b.y1 - b.y0 + 1 <= TARGET_GLYPH * 2.5);
  if (glyphs.length < 200) return whole;
  const step = 4;
  const bins = new Array(Math.ceil(width / step) + 1).fill(0);
  for (const b of glyphs) for (let x = Math.floor(b.x0 / step); x <= Math.floor(b.x1 / step); x += 1) bins[x] += 1;
  const few = glyphs.length * 0.002;
  let best = null;
  let from = null;
  for (let x = Math.floor((width * 0.35) / step); x <= Math.ceil((width * 0.65) / step) + 1; x += 1) {
    if (x <= (width * 0.65) / step && bins[x] <= few) { from ??= x; continue; }
    if (from != null && (!best || x - from > best[1] - best[0])) best = [from, x];
    from = null;
  }
  if (!best || (best[1] - best[0]) * step < TARGET_GLYPH * 2.5) return whole;
  const at = ((best[0] + best[1]) / 2) * step;
  const left = glyphs.filter((b) => b.x1 <= at).length;
  const right = glyphs.filter((b) => b.x0 >= at).length;
  if (left < glyphs.length * 0.2 || right < glyphs.length * 0.2) return whole;
  // What crosses the strip is a line set across the page: its rows are read whole, between the columns'.
  const strip = [best[0] * step, best[1] * step];
  const bands = glyphs.filter((b) => b.x1 >= strip[0] && b.x0 <= strip[1])
    .map((b) => [Math.max(0, b.y0 - TARGET_GLYPH * 0.6), Math.min(height, b.y1 + TARGET_GLYPH * 0.6)]).sort((a, b) => a[0] - b[0]);
  const runs = [];
  for (const [y0, y1] of bands) {
    if (runs.length && y0 <= runs.at(-1)[1]) { runs.at(-1)[1] = Math.max(runs.at(-1)[1], y1); runs.at(-1)[2] += 1; } else runs.push([y0, y1, 1]);
  }
  // One mark alone in the strip is a speck, not a title's letters.
  const merged = runs.filter((run) => run[2] >= 2);
  const pieces = [];
  let y = 0;
  for (const [y0, y1] of [...merged, [height, height]]) {
    if (y0 - y > TARGET_GLYPH) pieces.push([0, y, at, y0], [at, y, width, y0]);
    if (y1 > y0) pieces.push([0, y0, width, y1]);
    y = y1;
  }
  return pieces.map((piece) => piece.map(Math.round));
}

/**
 * The page's words, read a piece at a time and placed on the page: `{ words, columns }`. `columns` is
 * true where the pieces are two columns of text and not the two sides of one table, and each word then
 * carries its `column`, 0 or 1.
 */
async function readWords(print, blobs, engine) {
  const pieces = readingPieces(blobs, print.width, print.height);
  if (pieces.length === 1) return { words: (await engine.recognize(encodePgm(print))).words, columns: false };
  const at = pieces.find(([x0, , x1]) => x0 === 0 && x1 < print.width)[2];
  const out = [];
  for (const [x0, y0, x1, y1] of pieces) {
    const { words } = await engine.recognize(encodePgm(cropGray(print, [x0, y0, x1, y1])));
    const placed = words.map((w) => ({ ...w, baseline: w.baseline + y0, bbox: [w.bbox[0] + x0, w.bbox[1] + y0, w.bbox[2] + x0, w.bbox[3] + y0] }));
    // A line across both columns goes with the left one, whole.
    const across = placed.some((w) => w.bbox[0] < at && w.bbox[2] > at);
    for (const w of placed) out.push({ ...w, column: !across && w.bbox[0] >= at ? 1 : 0 });
  }
  return { words: out, columns: apart(out) };
}

/**
 * Whether the lines of two columns are set apart from one another. A table's right side has a line level
 * with each of its left side's; two columns of text are level only where they happen to be.
 */
function apart(words) {
  const levels = (column) => {
    const out = [];
    for (const y of words.filter((w) => w.column === column).map((w) => w.baseline).sort((p, q) => p - q)) {
      if (out.length && y - out.at(-1).at(-1) <= TARGET_GLYPH / 4) out.at(-1).push(y); else out.push([y]);
    }
    return out.map((ys) => ys[Math.floor(ys.length / 2)]);
  };
  const left = levels(0);
  const right = levels(1);
  const level = right.filter((y) => left.some((z) => Math.abs(y - z) < TARGET_GLYPH / 8)).length;
  return Math.min(left.length, right.length) >= 12 && level < Math.min(left.length, right.length) * 0.75;
}

/** The image as a binary PGM, a format every build of the recogniser reads. */
export function encodePgm(img) {
  const head = new TextEncoder().encode(`P5\n${img.width} ${img.height}\n255\n`);
  const out = new Uint8Array(head.length + img.data.length);
  out.set(head);
  out.set(img.data, head.length);
  return out;
}

/** A piece of the image, `[x0, y0, x1, y1]`, with `pad` pixels of paper round it. */
export function cropGray(img, [x0, y0, x1, y1], pad = 0) {
  const ax = Math.max(0, Math.floor(x0));
  const ay = Math.max(0, Math.floor(y0));
  const bx = Math.min(img.width, Math.ceil(x1));
  const by = Math.min(img.height, Math.ceil(y1));
  const w = Math.max(1, bx - ax);
  const h = Math.max(1, by - ay);
  const out = grayImage(w + pad * 2, h + pad * 2, 255);
  for (let y = 0; y < h; y += 1) {
    out.data.set(img.data.subarray((ay + y) * img.width + ax, (ay + y) * img.width + ax + w), (y + pad) * out.width + pad);
  }
  return out;
}

/** The resolution a page that is one picture was scanned at, in dpi; null where the page is not one. */
async function scannedDpi(pdfPage, base) {
  const { fnArray, argsArray } = await pdfPage.getOperatorList();
  let widest = 0;
  for (let i = 0; i < fnArray.length; i += 1) {
    // Paint a picture: pdf.js gives its name, width and height, or the picture itself.
    const [first, width, height] = Array.isArray(argsArray[i]) ? argsArray[i] : [];
    const w = typeof first === 'string' ? width : first?.width;
    const h = typeof first === 'string' ? height : first?.height;
    if (!(w > 200 && h > 200)) continue;
    // Only a picture the shape of the page covers it.
    if (Math.abs((w / h) / (base.width / base.height) - 1) < 0.04) widest = Math.max(widest, w);
  }
  return widest ? widest / (base.width / 72) : null;
}

/**
 * A PDF page drawn as grey at `dpi`: `{ gray, dpi }`. `createCanvas(width, height)` gives a canvas pdf.js
 * can draw into (the page's own, an OffscreenCanvas, or Node's @napi-rs/canvas in the tests). A page
 * so large that `dpi` would pass `maxPixels` is drawn at the resolution that fits, and says which.
 *
 * A page that is a scan whose print is small at `dpi` is drawn again larger (`fit`), at a whole number of
 * times the scan's own resolution. pdf.js draws a black and white scan a pixel for a pixel, so a 200 dpi
 * one at 300 has every other pixel doubled and every stroke one of two widths: Roland's D-50 manual lost
 * a third of its numbers to that. Its stairs are then smoothed.
 */
export async function renderPdfPageGray(doc, number, { dpi = 300, createCanvas, maxPixels = 45e6, fit = true } = {}) {
  const page = await doc.getPage(number);
  const draw = async (at) => {
    const base = page.getViewport({ scale: 1 });
    let scale = at / 72;
    if (base.width * base.height * scale * scale > maxPixels) scale = Math.sqrt(maxPixels / (base.width * base.height));
    const viewport = page.getViewport({ scale });
    const width = Math.max(1, Math.ceil(viewport.width));
    const height = Math.max(1, Math.ceil(viewport.height));
    const canvas = createCanvas(width, height);
    await page.render({ canvas, viewport, background: '#ffffff' }).promise;
    const { data } = canvas.getContext('2d').getImageData(0, 0, width, height);
    return { gray: grayFromRgba(data, width, height), dpi: scale * 72 };
  };
  try {
    const base = page.getViewport({ scale: 1 });
    const first = await draw(dpi);
    if (!fit || first.dpi < dpi) return first;
    const native = await scannedDpi(page, base);
    if (!native || native >= dpi) return first;
    const enlarge = printScale(first.gray);
    const most = Math.floor(Math.sqrt(maxPixels / (base.width * base.height)) / (native / 72));
    const times = Math.min(most, Math.round((dpi * enlarge) / native));
    if (enlarge <= 1.1 || native * times <= dpi) return first;
    const drawn = await draw(native * times);
    for (let i = 0; i < STAIRS; i += 1) drawn.gray = smoothGray(drawn.gray);
    return drawn;
  } finally {
    page.cleanup?.();
  }
}

// --- The recogniser -------------------------------------------------------------------------------

/**
 * An engine over a tesseract.js worker (`createWorker('eng', OEM.LSTM_ONLY, ...)`), as readScannedPage
 * wants one: `recognize(pgm, { digits, hex, byte })` gives `{ words: [{ text, confidence, bbox, baseline, size }] }`.
 * `psm` is tesseract.js's PSM table. The worker is the caller's to make and to end.
 */
export function tesseractEngine(worker, psm) {
  let mode = null;
  const setMode = async (digits, hex, byte) => {
    const want = byte ? 'byte' : hex ? 'hex' : digits ? 'digits' : 'page';
    if (mode === want) return;
    mode = want;
    await worker.setParameters(byte
      // A byte of a message diagram ("F0H", "41H") or a printed example ("F0"): two hex digits and the
      // H after them. Without it, F0H's O came back an O, as it does on a page read whole.
      ? { tessedit_char_whitelist: '0123456789ABCDEFH', tessedit_pageseg_mode: psm.SINGLE_LINE, user_defined_dpi: '300' }
      : hex
      // An address column's charset (S4): the hex digits and the space between bytes, so a B stays a B.
      // Measured on a drawn address map (2026-12-17): as one line with the space allowed, every address
      // read right at 72-95; without the space, the same right reading at 0-29; and as one word or a
      // raw line, "00 0B" came back "0008" for each B, the one misreading nobody would see.
      ? { tessedit_char_whitelist: '0123456789ABCDEF ', tessedit_pageseg_mode: psm.SINGLE_LINE, user_defined_dpi: '300' }
      : digits
      ? { tessedit_char_whitelist: '0123456789-+', tessedit_pageseg_mode: psm.SINGLE_LINE, user_defined_dpi: '300' }
      // The page as one block of lines. The modes that look for prose's paragraphs and columns, or
      // for scattered words, drop a chart's lone digits: a "7" alone in its column reads as a speck.
      // Only the words' places are used, and S1 rebuilds the lines and columns from those.
      : { tessedit_char_whitelist: '', tessedit_pageseg_mode: psm.SINGLE_BLOCK, user_defined_dpi: '300' });
  };
  return {
    async recognize(pgm, { digits = false, hex = false, byte = false } = {}) {
      await setMode(digits, hex, byte);
      const { data } = await worker.recognize(pgm, {}, { text: false, blocks: true });
      return { words: wordsFromBlocks(data?.blocks ?? []) };
    },
  };
}

function wordsFromBlocks(blocks) {
  const words = [];
  for (const block of blocks) {
    for (const paragraph of block.paragraphs ?? []) {
      for (const line of paragraph.lines ?? []) {
        const height = line.rowAttributes?.row_height || (line.bbox.y1 - line.bbox.y0);
        const base = line.baseline;
        for (const word of line.words ?? []) {
          const text = String(word.text ?? '').trim();
          if (!text) continue;
          const mid = (word.bbox.x0 + word.bbox.x1) / 2;
          let baseline = word.bbox.y1;
          if (base?.has_baseline !== false && base && base.x1 !== base.x0) {
            baseline = base.y0 + ((base.y1 - base.y0) * (mid - base.x0)) / (base.x1 - base.x0);
          }
          words.push({
            text, confidence: Number(word.confidence) || 0,
            bbox: [word.bbox.x0, word.bbox.y0, word.bbox.x1, word.bbox.y1], baseline, size: height,
          });
        }
      }
    }
  }
  return words;
}

// --- A page from its picture ----------------------------------------------------------------------

// Glyphs a recogniser reading words gives for a digit.
const LOOKS_LIKE_DIGIT = { O: '0', o: '0', D: '0', Q: '0', I: '1', l: '1', '|': '1', i: '1', '!': '1', ']': '1', '[': '1', Z: '2', z: '2', S: '5', s: '5', $: '5', G: '6', b: '6', B: '8', '&': '8', g: '9', q: '9', '\u00a9': '9', '\u00ae': '8', '\u00a7': '5' };

/** A word that is a number, or a number misread: digits, signs, a range's dash, and digits' look-alikes. */
function numberLike(text) {
  if (text.length > 9) return false;
  if (!/^[-+\u2013\u2212]?[0-9A-Za-z|!$&\u00a9\u00ae\u00a7[\]]+(?:[-\u2013\u2212][-+]?[0-9A-Za-z|!$&\u00a9\u00ae\u00a7[\]]+)?$/.test(text)) return false;
  const chars = [...text.replace(/[-+\u2013\u2212]/g, '')];
  const digits = chars.filter((c) => /[0-9]/.test(c)).length;
  const alike = chars.filter((c) => !/[0-9]/.test(c) && LOOKS_LIKE_DIGIT[c]).length;
  // All of it a digit or a look-alike, and a word of letters ("Saw", "Off") is a word.
  if (digits + alike !== chars.length) return false;
  if (!digits) return chars.length === 1 && /[O|\u00a9\u00ae\u00a7$&!]/.test(chars[0]);
  return true;
}

/** The marks of ink no word was read from, the size of a character: what the reading left out. */
function unreadInk(blobs, words) {
  const boxes = words.map((w) => w.bbox);
  return (blobs ?? []).filter((b) => {
    const h = b.y1 - b.y0 + 1;
    if (h < 6 || b.x1 - b.x0 + 1 > h * 2) return false;
    return !boxes.some(([x0, y0, x1, y1]) => b.x0 >= x0 - 2 && b.x1 <= x1 + 2 && b.y0 >= y0 - 2 && b.y1 <= y1 + 2);
  });
}

/**
 * How wide a digit is on this page, for its height: from the numbers of two digits or more, the
 * median. Type differs (a typewriter's digits are wide), so it is measured, not assumed.
 */
function pageDigitWidth(words) {
  const ratios = words.filter((w) => /^\d{2,3}$/.test(w.text))
    .map((w) => (w.bbox[2] - w.bbox[0]) / (w.text.length * Math.max(1, w.bbox[3] - w.bbox[1])));
  return ratios.length >= 3 ? median(ratios) : 0.72;
}

/**
 * Whether a number's box holds more than its digits: room for most of another digit (two digits that
 * ran together read as one), or more marks of ink a digit tall than digits read.
 */
function moreThanRead(word, blobs, digitWidth, { hex = false } = {}) {
  const [x0, y0, x1, y1] = word.bbox;
  const h = Math.max(1, y1 - y0);
  // In hex, a diagram's H after its byte is a mark of its own too.
  const digits = (word.text.match(hex ? /[0-9A-Fa-fHh]/g : /[0-9]/g) ?? []).length || 1;
  if (/^\d+$/.test(word.text) && (x1 - x0) / h > (digits + 0.6) * digitWidth) return true;
  const marks = (blobs ?? []).filter((b) => b.x0 >= x0 - 1 && b.x1 <= x1 + 1 && b.y0 >= y0 - 1 && b.y1 <= y1 + 1 && b.y1 - b.y0 + 1 >= h * 0.45);
  return marks.length > digits;
}

/**
 * Whether such a mark, as tall as a digit, stands on the word's line within a character of it, or
 * reaches out of the word's box: two digits run together into one mark, and the box drawn round only
 * the one read ("102" read as "02", its 1 joined to the 0: on Windows, a fax-quality chart's Delay
 * Feedback came back as CC 2 with both readings agreeing).
 */
function inkBeside([x0, y0, x1, y1], marks) {
  const h = Math.max(1, y1 - y0);
  return marks.some((b) => {
    const bh = b.y1 - b.y0 + 1;
    if (bh < h * 0.45 || bh > h * 1.4) return false;
    const overlap = Math.min(b.y1, y1) - Math.max(b.y0, y0);
    if (overlap < bh * 0.6) return false;
    return (b.x1 < x0 && x0 - b.x1 <= h * 0.8) || (b.x0 > x1 && b.x0 - x1 <= h * 0.8)
      || (b.x0 < x0 - h * 0.2 && b.x1 > x0) || (b.x1 > x1 + h * 0.2 && b.x0 < x1);
  });
}

/**
 * How far a page's print may have been enlarged and its numbers still be trusted. Past it the
 * characters were under twelve or so pixels tall on the picture (a fax, a photograph from across the
 * room), where an 8 and a 2, a 7 and a 4, are a few pixels apart: both readings agreed on "20" for 80
 * and "4" for 7, at confidences right readings had too, and no second look tells them apart. The names
 * still come out; the numbers are left out, and each row says why.
 */
const COARSE_SCALE = 2.2;

// What an address cell looks like as first read: two to four pairs of hex digits or their look-alikes.
const ADDRESS_LOOK = /^(?:[0-9A-Fa-fOoQIli|SsZzG]{2}\s?){2,4}[hH]?$/;
const HEX_ALIKE = { O: '0', o: '0', Q: '0', I: '1', l: '1', i: '1', '|': '1', S: '5', s: '5', Z: '2', z: '2', G: '6' };
const asHex = (text) => [...text].map((c) => HEX_ALIKE[c] ?? c).join('').toUpperCase().replace(/H$/, '');

/**
 * One word of an address read again as hex digits: its hex, or null when the two readings differ,
 * the second is unsure, or there is more ink than was read. The word's number verdict says so, so
 * the row's notes do (scanNotes).
 */
async function hexAgain(word, ink, engine, blobs, unread, digitWidth) {
  const [x0, y0, x1, y1] = word.bbox;
  const pad = Math.round((y1 - y0) * 0.6) + 4;
  const second = (await engine.recognize(encodePgm(cropGray(ink, [x0 - 2, y0 - 2, x1 + 2, y1 + 2], pad)), { hex: true })).words;
  const again = second.map((w) => w.text).join('').replace(/\s+/g, '').toUpperCase();
  const sure = second.length ? Math.min(...second.map((w) => w.confidence)) : 0;
  const first = asHex(word.text);
  const lost = inkBeside(word.bbox, unread) || moreThanRead({ ...word, text: first }, blobs, digitWidth, { hex: true });
  const fine = !lost && again === first.replace(/\s+/g, '') && (sure >= HEX_SURE || /^[0-9]+$/.test(word.text));
  word.number = { first: word.text, second: again, confidence: Math.round(sure), hex: true,
    verdict: fine ? (first === word.text.toUpperCase() ? 'agree' : 'corrected') : 'unreadable', ...(lost ? { lost } : {}) };
  return fine ? first : null;
}

// A message diagram's literal byte as first read ("F0H", "FOH", "4lH") or a printed example's ("FO").
// Lower-case letters are the diagram's own names for its parts (aaH, sum, bl) and are left alone.
const BYTE_LOOK = /^[0-9A-FOQIl|SZG]{2}[Hh]?$/;
const STARTS = /^F[0OQ][Hh]?$/;
const ENDS = /^F[7T][Hh]?$/;
const BYTE_RUN = /^(?:[0-9A-FOQIl|SZG]{2}){2,4}$/;

/**
 * A line that is a message diagram or an example of one: it starts a SysEx message (F0, as read) and
 * has at least four bytes in it. The format reader (manualFormat.js) takes its template from it.
 */
/**
 * A message diagram's part names put right where a letter was read for another:
 * - one letter between two named with two ("ssH tH uuH"): a letter lost from it;
 * - the low part of a high, middle and low set ("bh, bi" for bh, bl): an l read as an i, a 1 or a bar.
 * Anything else is left as read; a name nobody prints is for the message reader to leave out.
 */
export function mendPartNames(read) {
  const out = read.slice();
  const doubled = (t) => /^([a-z])\1[Hh]?,?$/.test(t ?? '');
  for (let k = 1; k < out.length - 1; k++) {
    if (/^[a-z][Hh]?,?$/.test(out[k]) && doubled(out[k - 1]) && doubled(out[k + 1])) out[k] = out[k][0] + out[k];
  }
  const high = new Set(out.map((t) => /^([a-z])[hm][Hh]?,?$/.exec(t ?? '')?.[1]).filter(Boolean));
  for (let k = 0; k < out.length; k++) {
    const m = /^([a-z])[i1I|!j]([Hh]?,?)$/.exec(out[k] ?? '');
    if (m && high.has(m[1])) out[k] = `${m[1]}l${m[2]}`;
  }
  return out;
}

const diagramLine = (words) => words.some((w) => STARTS.test(core(w.text))) && words.filter((w) => BYTE_LOOK.test(core(w.text))).length >= 4;

/** A word with the comma after it left off: Yamaha prints a message as F0, 43, 1n, ... F7. */
const core = (text) => text.replace(/[,.;]$/, '');

/**
 * A row of a diagram set as a table, a byte a line with what it is beside it ("41H   ID number
 * (Roland)"): its first word a byte with its H. Only that word is a byte; the rest is its name.
 */
const byteRow = (words) => words.length >= 2 && /^[0-9A-FOQIl|SZG]{1,3}[Hh]$/.test(words[0].text) && /[A-Za-z]{2}/.test(words.slice(1).map((w) => w.text).join(' '));

/**
 * How far a page may have been enlarged and a byte with a B, an 8 or a D in it still be trusted. On a
 * drawn diagram photographed as a phone would (enlarged 1.9 times), both readings of a 0B agreed on
 * 08 (2026-12-18). Such a byte is left out past it; the others are read as anywhere else.
 */
const BYTE_COARSE = 1.5;

/**
 * One byte of a message diagram read again as hex digits and an H: its two digits (with the H if it
 * had one), or null when the readings differ, the second is unsure, or there is more ink than was
 * read. As an address's (hexAgain), and said the same way in the word's number verdict.
 */
async function byteAgain(word, ink, engine, blobs, digitWidth) {
  const [x0, y0, x1, y1] = word.bbox;
  const pad = Math.round((y1 - y0) * 0.6) + 4;
  const text = core(word.text);
  const comma = text !== word.text;
  const first = asHex(text);
  const h = /[Hh]$/.test(text) ? 'H' : '';
  // The two digits alone, without the H: beside an H the recogniser was unsure of a right 00 or 0B
  // (0 to 40), and alone sure of it (85 and more). The H is the word's last mark as tall as a digit.
  const marks = (blobs ?? []).filter((b) => b.x0 >= x0 - 1 && b.x1 <= x1 + 1 && b.y0 >= y0 - 1 && b.y1 <= y1 + 1 && b.y1 - b.y0 + 1 >= (y1 - y0) * 0.45)
    .sort((a, b) => a.x0 - b.x0);
  // A comma after the byte is a mark below a digit's height, left out of the crop at the last digit's edge.
  const right = h && marks.length >= 3 ? marks.at(-1).x0 - 1 : comma && marks.length >= 2 ? marks.at(-1).x1 + 1 : x1;
  const crop = transformGray(cropGray(ink, [x0 - 2, y0 - 2, right + 1, y1 + 2], pad), { scale: 1.5 });
  const second = (await engine.recognize(encodePgm(crop), { byte: true })).words;
  const again = second.map((w) => w.text).join('').replace(/\s+/g, '').toUpperCase().replace(/H$/, '');
  const sure = second.length ? Math.min(...second.map((w) => w.confidence)) : 0;
  // A byte is two digits by what it is, so a digit joined to it and missed ("102" read "02", which
  // inkBeside is for) cannot pass for one; and the bytes of a diagram stand a space apart, where a
  // blurred neighbour's ink reaches. Two readings agreeing, the second sure, stand. An unsure second
  // reading of digits stands only if no more marks are in the box than were read: on a grainy page
  // a speck in it does not undo a sure reading.
  const lost = sure < HEX_SURE && moreThanRead({ ...word, text: first + h, bbox: [x0, y0, right, y1] }, blobs, digitWidth, { hex: true });
  let fine = again === first && (sure >= BYTE_SURE || (!lost && /^[0-9]+[Hh]?$/.test(text)));
  // Agreeing but unsure, with a letter in it (7F read 7F at 14): a third look, larger, decides. It stands
  // if it too reads the same and is sure of it.
  if (!fine && again === first && !lost) {
    const third = (await engine.recognize(encodePgm(transformGray(cropGray(ink, [x0 - 2, y0 - 2, right + 1, y1 + 2], pad), { scale: 2.5 })), { byte: true })).words;
    const read3 = third.map((w) => w.text).join('').replace(/\s+/g, '').toUpperCase().replace(/H$/, '');
    fine = read3 === first && third.length > 0 && Math.min(...third.map((w) => w.confidence)) >= BYTE_SURE;
  }
  word.number = { first: word.text, second: again, confidence: Math.round(sure), hex: true,
    verdict: fine ? (first + h === text.toUpperCase() ? 'agree' : 'corrected') : 'unreadable', ...(lost ? { lost } : {}) };
  return fine ? first + h : null;
}

const asDigits = (text) => [...text].map((c) => LOOKS_LIKE_DIGIT[c] ?? c).join('').replace(/[\u2013\u2212]/g, '-');

/**
 * A page from its picture, as S1's lines. `gray` is the page (from a PDF drawn at about 300 dpi, or an
 * image file); `engine` reads it (tesseractEngine); `enlarged` is how much past 300 dpi it was drawn. Returns `{ lines, width, height, image, angle,
 * scale, curl, words }`, where `image` is the conditioned page the lines' boxes are measured on.
 */
export async function readScannedPage(gray, engine, { signal = null, enlarged = 1 } = {}) {
  const { ink, gray: shown, angle, scale: resized, curl, blobs } = conditionScan(gray);
  // How much larger the print is read than a page at 300 dpi has it, however that came about: what
  // says whether its numbers can be trusted (COARSE_SCALE).
  const scale = resized * enlarged;
  if (signal?.aborted) throw abortError();
  const print = printOf(ink, shown);
  const { words, columns } = await readWords(print, blobs, engine);
  const unread = unreadInk(blobs, words);
  const digitWidth = pageDigitWidth(words);
  const runs = [];
  let checked = 0;
  for (const word of words) {
    const scan = { text: word.text, confidence: Math.round(word.confidence), bbox: word.bbox };
    let text = word.text;
    if (numberLike(word.text)) {
      if (signal?.aborted) throw abortError();
      checked += 1;
      const [x0, y0, x1, y1] = word.bbox;
      const pad = Math.round((y1 - y0) * 0.6) + 4;
      // The word alone, with paper round it, as digits only.
      const piece = cropGray(print, [x0 - 2, y0 - 2, x1 + 2, y1 + 2], pad);
      const look = async (scale) => {
        const second = (await engine.recognize(encodePgm(scale === 1 ? piece : transformGray(piece, { scale })), { digits: true })).words;
        return { text: second.map((w) => w.text).join(''), sure: second.length ? Math.min(...second.map((w) => w.confidence)) : 0 };
      };
      let { text: again, sure } = await look(1);
      // A lone digit is so little to go on that a look at it may come back with nothing at all. Nothing
      // is no second reading, for or against: it is looked at again, smaller and then larger.
      for (const scale of [0.8, 1.5]) if (!again) ({ text: again, sure } = await look(scale));
      scan.number = { first: word.text, second: again, confidence: Math.round(sure) };
      const plain = /^[-+]?\d+(?:-[-+]?\d+)?$/.test(word.text.replace(/[\u2013\u2212]/g, '-'));
      if (scale >= COARSE_SCALE) {
        scan.number.verdict = 'unreadable';
        scan.number.coarse = true;
      } else if (inkBeside(word.bbox, unread) || moreThanRead(word, blobs, digitWidth)) {
        // More ink than the digits read: a digit the reading lost ("113" read as "13", "11" as "1"
        // where the two ran together), which a second look at the same box does not see either.
        scan.number.verdict = 'unreadable';
        scan.number.lost = true;
      } else if (plain && again === asDigits(word.text)) {
        scan.number.verdict = 'agree';
      } else if (again && asDigits(word.text) === again && sure >= DIGITS_SURE) {
        // "O3" read again as "03": the look-alike put right, and said so.
        scan.number.verdict = 'corrected';
        text = again;
      } else if (again && sure >= DIGITS_SURE && !/[0-9]/.test(word.text)) {
        // A lone mark the first reading could not place ("\u00a9") that is plainly a digit alone.
        scan.number.verdict = 'corrected';
        text = again;
      } else {
        scan.number.verdict = 'unreadable';
      }
    }
    const [x0, , x1] = word.bbox;
    runs.push({ text, x0, x1, y: word.baseline, size: Math.max(4, word.size), scan, column: word.column });
  }
  // Two columns of text are a page each: the left one's lines, then the right one's.
  const lines = columns ? [0, 1].flatMap((column) => linesFromRuns(runs.filter((r) => r.column === column)))
    : linesFromRuns(runs, { width: ink.width });
  for (const [i, line] of lines.entries()) {
    line.line = i + 1;
    // Sizes in points, as a text PDF's are, so a page of each in one manual agree on what a heading is.
    line.size /= PIXELS_PER_POINT;
    let changed = false;
    // A message diagram, or an example of one: each of its bytes read again as hex (byteAgain), and a
    // device byte's 0n put right where an O was read for its 0. A byte not read for certain is a "?",
    // and the format reader leaves the message out rather than build it with a guessed byte.
    const lineWords = [...(line.scan ?? [])].sort((a, b) => a.bbox[0] - b.bbox[0]);
    const whole = diagramLine(lineWords);
    if (whole || byteRow(lineWords)) {
      for (const cell of line.cells) {
        const words = lineWords.filter((w) => w.bbox[0] >= cell.x0 - 2 && w.bbox[2] <= cell.x1 + 2);
        const read = [];
        for (const w of words) {
          if (!whole && w !== lineWords[0]) { read.push(w.text); continue; }
          // The comma after a byte stays as printed (a period read for it put back), and the byte is
          // read without it.
          const tail = whole && w.text !== core(w.text) ? ',' : '';
          const at = read.length;
          // A row's byte read with a digit missing or one too many ("4H" for 41H) is no byte at all.
          if (!whole && !BYTE_LOOK.test(w.text)) {
            w.number = { first: w.text, second: '', confidence: 0, hex: true, verdict: 'unreadable' };
            read.push('?');
            continue;
          }
          // The message's start and end are F0 and F7 by what a SysEx message is, whatever was read
          // for their second digit: an O for the 0, which read again in hex digits alone vanished.
          if (STARTS.test(core(w.text)) && !read.some((t) => t !== '?' && BYTE_LOOK.test(t))) read.push(`F0${/[Hh]$/.test(core(w.text)) ? 'H' : ''}`);
          else if (ENDS.test(core(w.text)) && w === words.at(-1)) read.push(`F7${/[Hh]$/.test(core(w.text)) ? 'H' : ''}`);
          else if (BYTE_LOOK.test(core(w.text)) || (whole && BYTE_RUN.test(core(w.text)))) {
            if (signal?.aborted) throw abortError();
            if (scale >= COARSE_SCALE) {
              w.number = { first: w.text, second: '', confidence: 0, hex: true, verdict: 'unreadable', coarse: true };
              read.push('?');
            } else {
              // Bytes run together into one word ("1014" for 10 14) are two digits each all the same.
              let byte = await byteAgain(w, ink, engine, blobs, digitWidth);
              if (byte != null && scale >= BYTE_COARSE && /[8BD]/.test(byte.replace(/H$/, ''))) {
                w.number = { ...w.number, verdict: 'unreadable', coarse: true };
                byte = null;
              }
              read.push(byte == null ? '?' : byte.replace(/H$/, '').length > 2 ? byte.match(/../g).join(' ') : byte);
            }
          } else {
            // A part's name with a speck read into it ("c\u00a2cH" for ccH): the speck left out.
            const bare = core(w.text).replace(/[^\x21-\x7e]/g, '');
            const part = /^[a-z]{1,4}[Hh]?$/.test(bare) ? bare : core(w.text);
            read.push(part.replace(/^[OoQ](?=n[Hh]?$)/, '0').replace(/^[Il|](?=n[Hh]?$)/, '1'));
          }
          if (tail && read.length > at && read.at(-1) !== '?') read[read.length - 1] += tail;
        }
        if (words.length) cell.text = mendPartNames(read).join(' ');
      }
      line.text = line.cells.map((cell) => cell.text).join('   ');
      continue;
    }
    for (const cell of line.cells) {
      const words = (line.scan ?? []).filter((w) => w.bbox[0] >= cell.x0 - 2 && w.bbox[2] <= cell.x1 + 2);
      // An address (S4): read again in the hex digits alone, every word of it. A digits-only second
      // look turns a B into an 8 with confidence, which in an address is the one mistake nobody sees.
      // A digit in it, too: "EQ Bass" is two words of hex-shaped letters, and a name.
      const first = words.map((w) => w.text).join(' ');
      if (words.length && ADDRESS_LOOK.test(first) && /[0-9]/.test(first)) {
        if (signal?.aborted) throw abortError();
        const read = [];
        for (const w of words) {
          if (scale >= COARSE_SCALE) {
            w.number = { first: w.text, second: '', confidence: 0, hex: true, verdict: 'unreadable', coarse: true };
            read.push(null);
          } else read.push(await hexAgain(w, ink, engine, blobs, unread, digitWidth));
        }
        cell.text = read.includes(null) ? '?' : read.join(' ');
        changed = true;
        continue;
      }
      // A number that could not be read is not used where it stands alone in its cell, as a CC does:
      // the cell is left saying so. Inside a name ("LFO 1 Wave") it stays as read, and the row says so.
      const alone = words.some((w) => w.number?.verdict === 'unreadable' && w.text === cell.text
        && Math.abs(w.bbox[0] - cell.x0) < 2 && Math.abs(w.bbox[2] - cell.x1) < 2);
      if (alone) { cell.text = '?'; changed = true; }
    }
    if (changed) line.text = line.cells.map((cell) => cell.text).join('   ');
  }
  return { lines, width: ink.width, height: ink.height, image: shown, angle, scale, curl, words: words.length, numbersChecked: checked };
}

function abortError() {
  const error = new Error('Stopped');
  error.name = 'AbortError';
  return error;
}

/**
 * What reading a picture knew about each row, said in its notes: words it was unsure of, and numbers
 * it read twice. Rows from text pages are left as they are. Changes `rows` in place and returns them.
 */
export function scanNotes(rows, pages) {
  const byPage = new Map((pages ?? []).filter((page) => page.scanned).map((page) => [page.number, page]));
  for (const row of rows ?? []) {
    const page = byPage.get(row.page);
    if (!page) continue;
    row.scanned = true;
    // The row's own line and the option lines it took in, by its box.
    const lines = page.lines.filter((line) => line.line === row.line
      || (row.bbox && line.bbox && line.bbox[1] >= row.bbox[1] - 1 && line.bbox[3] <= row.bbox[3] + 1
        && line.bbox[0] < row.bbox[2] && line.bbox[2] > row.bbox[0]));
    const words = lines.flatMap((line) => line.scan ?? []);
    // A counted table's row says itself what was made of its numbers (offsetTables.js); only its name is
    // the reading's word.
    const unsure = words.filter((w) => !w.number && w.confidence < WORD_UNSURE && /[A-Za-z]/.test(w.text)
      && (!row.offsetRow || row.name.includes(w.text)));
    if (unsure.length) {
      row.notes.push(`Hard to read on the picture: ${unsure.map((w) => `\u201c${w.text}\u201d`).join(', ')}. Check the spelling against the page.`);
      if (unsure.some((w) => w.confidence < WORD_DOUBTFUL)) row.accepted = false;
    }
    if (row.offsetRow) continue;
    for (const w of words) {
      const n = w.number;
      if (!n || n.verdict === 'agree') continue;
      if (n.verdict === 'corrected') row.notes.push(`Read \u201c${n.first}\u201d at first and \u201c${n.second}\u201d as a number: check it against the page.`);
      else if (n.coarse) row.notes.push(`The picture's print is too small for its numbers to be trusted (\u201c${n.first}\u201d was read), so it was left out: type it in from the page, or read a sharper scan (300 dpi reads best).`);
      else if (n.lost) row.notes.push(`A number reads \u201c${n.first}\u201d, but there is ink beside it that was not read: a digit may be missing, so it was left out. Type it in from the page if the row needs it.`);
      else row.notes.push(`A number could not be read for certain (\u201c${n.first}\u201d${n.second && n.second !== n.first ? `, or \u201c${n.second}\u201d` : ''}), so it was left out: type it in from the page if the row needs it.`);
    }
  }
  return rows;
}
