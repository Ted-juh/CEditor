// manualImport.js — S1 of reading a device profile out of its maker's manual
// (docs/design/tier-3-moonshots.md §1, "Profile from the manual").
//
// What S1 reads, and from what. A manual whose PDF carries text (made by a word processor, or a scan
// somebody already ran OCR over), or a plain-text transcription of one. From it: parameter names,
// their groups, the labels of their options, and the CC numbers of a control change chart; and (S4)
// the addresses of a SysEx address table, as candidates the table's own order has checked
// (settleAddresses). Nothing else: no encodings, no message formats, no dumps. A page that is only a
// picture is counted and left until it is read as one (S2, manualScan.js, gives it lines like a text
// page's and marks it `scanned`).
//
// The rule the design makes non-negotiable, held by test/manualImport.test.js: a manual import never
// writes a confirmed parameter. Every row is a candidate carrying the page, line and table it was
// read from, every parameter it becomes is marked imported and unverified, and the model lands as
// `structural-only`. The hardware is what promotes a parameter, not the page.
//
//   readManualPdf(bytes, { pdfjs, onProgress })  the PDF's text, page by page, as lines of cells with
//                                                 positions; `doc` stays open for drawing its pages
//   readManualText(text)                          the same from a plain-text transcription
//   findCandidates(pages)                         { rows, tables }: what the lines say, row by row
//   candidatesToModel(rows, source)               { ok, profile, summary, errors }: the accepted rows
//                                                 as a DPD model, validated against the schema
//   addCandidatesToModel(model, rows, source)     the accepted rows added to a model already open
//   linkToFormat(model, merged)                   address map parameters sent through the change message
//
// How rows are recognised. A chart is a grid, and its meaning lives in which column a cell sits in, so
// a page is first rebuilt as lines of cells from where pdf.js says each run of text is: runs on one
// baseline make a line, and a gap wider than about a character makes a new cell. Two-column pages are
// split at their gutter first, so a table in the left column is not interleaved with the right. Then:
//   - A header line ("CC#  Parameter  Range") names the columns, and the rows under it are read by
//     position, the way a person reads the table. It holds until another header, a new chart's
//     heading, or a run of prose.
//   - With no header, each cell is read for what it looks like: a controller number, a name, a range
//     ("0-127", "-64 - +63"), options ("0: Saw, 1: Square", "Off/On"). A bare number counts as a CC
//     only under a control change heading; "CC74" counts anywhere.
//   - A line that is only options ("  2: Triangle") under a row adds to that row's options.
//   - A short line in larger type, in capitals, or numbered ("3.2 Filter") is a heading: the group of
//     the rows under it.
// Every guess the reader makes is said in the row's notes, and the rows it doubts are left unticked.

import { validateProfile } from '../generated/dpd/validate.mjs';
import { addressColumns, describeBlock, deviceAddress, lineKey, readAddressMap } from './addressMap.js';
import { dumpCandidates, trimLayout } from './manualDump.js';
import { offsetCandidates } from './offsetTables.js';
import { byteTables } from './byteTables.js';
import { findMessages } from './manualFormat.js';

/** The files it reads, for a file dialog. */
export const MANUAL_EXTENSIONS = ['.pdf', '.txt'];

/** Fewer printable characters than this on a page and it is a picture, not text. */
const TEXT_PAGE_MINIMUM = 24;

// --- Reading a PDF's text -----------------------------------------------------------------------

/**
 * A PDF manual's text layer, page by page. `{ ok: true, kind: 'pdf', doc, pages, pageCount,
 * imageOnlyPages, title }` or `{ ok: false, reason, error }`. Each page is `{ number, width, height,
 * imageOnly, lines }` in the page's own units (a point), y down; each line `{ line, text, cells:
 * [{ text, x0, x1 }], bbox: [x0, y0, x1, y1], size }`. `doc` stays open so its pages can be drawn
 * beside the rows: `closeManual` when done. `pdfjs`: the library, for Node (its legacy build).
 */
export async function readManualPdf(bytes, { pdfjs = null, onProgress = null, wasmUrl = '' } = {}) {
  const data = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes ?? []);
  if (!looksLikePdf(data)) return { ok: false, reason: 'not-pdf', error: 'This file is not a PDF.' };
  // pdf.js comes with the artwork reader, loaded on first use as it is there: not in the main chunk.
  const { openPdf } = await import('./pdfArtwork.js');
  const opened = await openPdf(data, { pdfjs, wasmUrl, fontFaces: !pdfjs });
  if (!opened.ok) return opened;
  const { doc } = opened;
  try {
    const pageCount = doc.numPages;
    const pages = [];
    for (let number = 1; number <= pageCount; number += 1) {
      onProgress?.(number, pageCount);
      const page = await doc.getPage(number);
      const viewport = page.getViewport({ scale: 1 });
      const content = await page.getTextContent();
      const lines = linesFromTextItems(content.items, { width: viewport.width, transform: viewport.transform });
      const printable = lines.reduce((sum, line) => sum + line.text.replace(/\s+/g, '').length, 0);
      pages.push({ number, width: viewport.width, height: viewport.height, imageOnly: printable < TEXT_PAGE_MINIMUM, lines });
      page.cleanup?.();
      // A manual runs to hundreds of pages, read in the editor's own page: let it draw now and then.
      if (number % 8 === 0) await new Promise((resolve) => { setTimeout(resolve, 0); });
    }
    const info = (await doc.getMetadata().catch(() => null))?.info ?? {};
    return {
      ok: true, kind: 'pdf', doc, pages, pageCount,
      imageOnlyPages: pages.filter((page) => page.imageOnly).map((page) => page.number),
      title: String(info.Title ?? '').trim(),
    };
  } catch (error) {
    doc.destroy?.();
    return { ok: false, reason: 'unreadable', error: `This PDF could not be read: ${error?.message || 'a page is damaged'}` };
  }
}

/** Lets go of a manual's PDF. */
export function closeManual(manual) {
  manual?.doc?.destroy?.();
}

function looksLikePdf(bytes) {
  const head = Array.from(bytes.subarray(0, Math.min(bytes.length, 1024)), (b) => String.fromCharCode(b)).join('');
  return head.includes('%PDF-');
}

/**
 * pdf.js's text runs as lines of cells. `transform` maps the page's space to the page as shown (the
 * viewport's: y down, the page's own turn applied); `width` is the page's shown width, for the gutter.
 */
export function linesFromTextItems(items, { width = 0, transform = [1, 0, 0, -1, 0, 0] } = {}) {
  const apply = (x, y) => [transform[0] * x + transform[2] * y + transform[4], transform[1] * x + transform[3] * y + transform[5]];
  const scale = Math.hypot(transform[0], transform[1]) || 1;
  const runs = [];
  for (const item of items ?? []) {
    const text = String(item?.str ?? '');
    if (!text.trim() || !Array.isArray(item.transform)) continue;
    const [a, b, c, d, e, f] = item.transform;
    const along = Math.hypot(a, b) || 1;
    const size = (Math.hypot(c, d) || item.height || 10) * scale;
    const runWidth = Number(item.width) || text.length * size * 0.5;
    const [sx, sy] = apply(e, f);
    const [ex, ey] = apply(e + (runWidth * a) / along, f + (runWidth * b) / along);
    // Text set sideways (a margin label) is not part of a table: skipped.
    if (Math.abs(ey - sy) > Math.abs(ex - sx) && Math.abs(ey - sy) > size) continue;
    runs.push({ text, x0: Math.min(sx, ex), x1: Math.max(sx, ex), y: sy, size });
  }
  return linesFromRuns(runs, { width });
}

/**
 * Runs of text placed on a page, `{ text, x0, x1, y, size }` (y the baseline, down the page), as
 * lines of cells: what pdf.js gives, and what a page read from a picture gives (manualScan.js).
 * A run may carry `scan` (what the reading of a picture knew about it); a line keeps its runs'.
 */
export function linesFromRuns(runs, { width = 0 } = {}) {
  const whole = groupLines(runs);
  // A strip of nothing down the middle is a page set in two columns, or only the gap between a
  // table's columns. Read both ways, and split only where that gives the more row-shaped lines.
  const gutter = findGutter(runs, width);
  let lines = whole;
  if (gutter != null) {
    const split = [...groupLines(runs.filter((r) => r.x1 <= gutter)), ...groupLines(runs.filter((r) => r.x1 > gutter))];
    if (rowShape(split) > rowShape(whole) * 1.25) lines = split;
  }
  lines.forEach((line, i) => { line.line = i + 1; });
  return lines;
}

/**
 * How much a page's lines look like a chart's rows: per line, the cells that read as a number, a
 * name, a range or options, counted where there are two or more and no more than one name and one
 * number. A line merging two columns' rows holds two names and two numbers, so it counts nothing.
 */
function rowShape(lines) {
  let score = 0;
  for (const line of lines) {
    let names = 0;
    let numbers = 0;
    let typed = 0;
    for (const cell of line.cells) {
      if (readControllerNumber(cell.text)) { numbers += 1; typed += 1; } else if (readRange(cell.text) || readOptions(cell.text, { minimum: 1 })) typed += 1;
      else if (looksLikeName(cell.text)) { names += 1; typed += 1; }
    }
    if (typed >= 2 && names <= 1 && numbers <= 1) score += typed;
  }
  return score;
}

/**
 * Where a page set in two columns divides, or null. A strip near the middle that no run crosses,
 * with text on both sides of it on enough lines to be columns rather than a ragged right margin.
 */
function findGutter(runs, width) {
  if (!(width > 0) || runs.length < 12) return null;
  const step = 2;
  const bins = new Array(Math.ceil(width / step) + 1).fill(0);
  for (const run of runs) {
    for (let x = Math.max(0, Math.floor(run.x0 / step)); x <= Math.min(bins.length - 1, Math.floor(run.x1 / step)); x += 1) bins[x] += 1;
  }
  const from = Math.floor((width * 0.35) / step);
  const to = Math.ceil((width * 0.65) / step);
  let best = null;
  let start = null;
  for (let x = from; x <= to + 1; x += 1) {
    if (x <= to && bins[x] === 0) {
      if (start == null) start = x;
    } else if (start != null) {
      if (!best || x - start > best.length) best = { start, length: x - start };
      start = null;
    }
  }
  // At least about a character's width of nothing.
  if (!best || best.length * step < 6) return null;
  const middle = (best.start + best.length / 2) * step;
  const left = runs.filter((r) => r.x1 <= middle).length;
  const right = runs.length - left;
  return left >= runs.length * 0.25 && right >= runs.length * 0.25 ? middle : null;
}

function groupLines(runs) {
  const sorted = [...runs].sort((p, q) => p.y - q.y || p.x0 - q.x0);
  const groups = [];
  for (const run of sorted) {
    const last = groups[groups.length - 1];
    if (last && Math.abs(run.y - last.y) <= Math.max(run.size, last.size) * 0.45) {
      last.runs.push(run);
      last.size = Math.max(last.size, run.size);
    } else {
      groups.push({ y: run.y, size: run.size, runs: [run] });
    }
  }
  return groups.map((group) => {
    const cells = cellsFromRuns(group.runs.sort((p, q) => p.x0 - q.x0), group.size);
    const x0 = Math.min(...group.runs.map((r) => r.x0));
    const x1 = Math.max(...group.runs.map((r) => r.x1));
    const scan = group.runs.filter((r) => r.scan).map((r) => r.scan);
    return {
      line: 0, text: cells.map((cell) => cell.text).join('   '), cells, size: group.size,
      bbox: [x0, group.y - group.size * 0.9, x1, group.y + group.size * 0.3],
      ...(scan.length ? { scan } : {}),
    };
  });
}

/** Runs on one line as cells: split where a run holds wide spacing, and where the gap between runs is wide. */
function cellsFromRuns(runs, size) {
  const parts = [];
  for (const run of runs) {
    const perChar = (run.x1 - run.x0) / Math.max(1, run.text.length);
    const pieces = /\s{2,}|\t/.test(run.text.trim()) ? splitWide(run.text) : [{ text: run.text.trim(), from: run.text.indexOf(run.text.trim()[0]) }];
    for (const piece of pieces) {
      parts.push({ text: piece.text, x0: run.x0 + piece.from * perChar, x1: run.x0 + (piece.from + piece.text.length) * perChar, wide: pieces.length > 1 });
    }
  }
  const cells = [];
  for (const part of parts) {
    const last = cells[cells.length - 1];
    const gap = last ? part.x0 - last.x1 : Infinity;
    if (!last || gap > size * 0.9) cells.push({ text: part.text, x0: part.x0, x1: part.x1 });
    else {
      last.text += gap > size * 0.12 ? ` ${part.text}` : part.text;
      last.x1 = Math.max(last.x1, part.x1);
    }
  }
  return cells.map((cell) => ({ ...cell, text: cell.text.replace(/\s+/g, ' ').trim() })).filter((cell) => cell.text);
}

function splitWide(text) {
  const out = [];
  const re = /\S+(?: \S+)*/g;
  let match;
  while ((match = re.exec(text))) out.push({ text: match[0], from: match.index });
  return out;
}

// --- Reading a transcription ----------------------------------------------------------------------

/**
 * A plain-text manual or transcription, as readManualPdf's pages: a page per form feed, a cell per
 * run of text two or more spaces (or a tab) from the next, positioned by character column.
 */
export function readManualText(text) {
  const pages = String(text ?? '').replace(/\r\n?/g, '\n').split('\f').map((pageText, i) => {
    const lines = [];
    pageText.split('\n').forEach((raw, index) => {
      const expanded = expandTabs(raw);
      const cells = splitWide(expanded).map((piece) => ({ text: piece.text, x0: piece.from, x1: piece.from + piece.text.length }));
      if (!cells.length) return;
      lines.push({ line: index + 1, text: expanded.trim(), cells, size: 1, bbox: null });
    });
    return { number: i + 1, width: 0, height: 0, imageOnly: false, lines };
  });
  return { ok: true, kind: 'text', doc: null, pages, pageCount: pages.length, imageOnlyPages: [], title: '' };
}

function expandTabs(line) {
  let out = '';
  for (const ch of line) {
    if (ch !== '\t') { out += ch; continue; }
    // To the next tab stop, and never less than the two spaces that make a cell boundary.
    let pad = 8 - (out.length % 8);
    if (pad < 2) pad += 8;
    out += ' '.repeat(pad);
  }
  return out;
}

// --- Recognising rows ------------------------------------------------------------------------------

const norm = (s) => String(s ?? '').replace(/[\u2010-\u2015\u2212]/g, '-').replace(/\u00a0/g, ' ').replace(/\s+/g, ' ').trim();

const CC_CONTEXT = /control\s*change|\bcc\s*(?:#|no|number|list|chart|map|assign|implementation)|\bcc\b.*\b(?:list|chart|map)|controller\s*(?:list|chart|map|assign|numbers?)|midi\s*cc/i;
const OTHER_CONTEXT = /\bn?rpn\b|system\s*exclusive|\bsysex\b|exclusive\s*message|address\s*map|parameter\s*address|program\s*change|note\s*(?:on|number)|bank\s*select\s*list|(?:patch|program|preset)\s*(?:list|names)/i;

const HEADER_WORDS = [
  ['cc', /^(?:midi\s*)?(?:ccs?|cc\s*#|cc\s*no\.?|cc\s*num(?:ber)?|control(?:ler)?\s*(?:#|no\.?|num(?:ber)?)|ctrl\.?\s*(?:#|no\.?)?|controller|control\s*change|#)$/i],
  ['name', /^(?:parameters?|parameter\s*name|name|function|control(?:ler)?\s*name|destination|assign(?:ed)?\s*(?:to|parameter))$/i],
  ['range', /^(?:range|values?|value\s*range|data|data\s*range|setting|settings|min\s*-\s*max|min\s*\/\s*max)$/i],
  ['group', /^(?:section|group|category|module|block|area)$/i],
  ['desc', /^(?:description|notes?|comments?|remarks?|explanation)$/i],
  ['address', /^(?:address|offset|start\s*address|addr\.?)$/i],
];

// A trailing mark is let go: a picture's "CC#" comes back as "CC\u00bb" as often as not. And the
// recogniser's other ways with it: a thin stroke before the # ("CCi#", "CC|#"), the # read as "it" or
// "H" ("CCit", "CCH"), a C doubled ("ccC#"). Each of those, met on a picture of a chart, left every
// number in it stuck to its name. A header is only taken as one on a line of headers, so none of
// these spellings is taken for a header word on its own.
const CC_MANGLED = /^c{2,3}\s*(?:[il1|!]?\s*#|[il1|!]?t|h)$/i;
const headerType = (text) => {
  const plain = CC_MANGLED.test(norm(text)) ? 'CC#' : norm(text);
  const bare = plain.replace(/[^A-Za-z0-9#.)]+$/, '');
  return HEADER_WORDS.find(([, re]) => re.test(plain) || (bare && re.test(bare)))?.[0] ?? null;
};

/** A controller number, as charts print one: 74, CC74, CC#74, #74, 74 (4Ah), 4AH, 0x4A. */
export function readControllerNumber(text) {
  const s = norm(text);
  let m = /^(?:cc|cc\s*#|#)\s*(\d{1,3})$/i.exec(s);
  if (m) return { n: Number(m[1]), marked: true };
  m = /^(\d{1,3})\s*[(/]\s*([0-9a-f]{1,2})\s*h?\s*\)?$/i.exec(s);
  if (m && parseInt(m[2], 16) === Number(m[1])) return { n: Number(m[1]), marked: true };
  // Hex is written with both digits ("0CH", "4AH"): "CH" alone is a name, not 12.
  m = /^(?:0x([0-9a-f]{1,2})|([0-9a-f]{2})h)$/i.exec(s);
  if (m) return { n: parseInt(m[1] ?? m[2], 16), marked: false, hex: true };
  m = /^(\d{1,3})$/.exec(s);
  if (m) return { n: Number(m[1]), marked: false };
  return null;
}

/** A range as charts print one: 0-127, 0 - 127, 0 to 127, (32 - 127), -64 - +63, 0~127, +/-63. */
export function readRange(text) {
  const s = norm(text);
  let m = /^\(?\s*([+-]?\d+)\s*(?:-|to|~|\.\.|\u2026)\s*([+-]?\d+)\s*\)?$/i.exec(s);
  if (m) {
    const a = Number(m[1]);
    const b = Number(m[2]);
    return a <= b ? { min: a, max: b } : null;
  }
  m = /^(?:\+\/-|\u00b1)\s*(\d+)$/.exec(s);
  if (m) return { min: -Number(m[1]), max: Number(m[1]) };
  return null;
}

/**
 * The value a synth shows, as a manual prints it beside or under the one it sends: "-63 - +63",
 * "-3 - +3", "-100.0 - +100.0 [cent]", "-64..+63". `{ min, max, unit?, precision? }`, or null. Only
 * a range that runs below zero or carries decimals or a unit: one like "1 - 16" is as likely a
 * second way of writing the range sent.
 */
export function readShown(text) {
  const s = norm(text);
  const m = /^\(?\s*([+-]?\d+(?:\.\d+)?)\s*(?:-|to|~|\.\.|\u2026)\s*([+-]?\d+(?:\.\d+)?)\s*\)?\s*(?:\[\s*([a-z%]+)\s*\]|([a-z%]+))?$/i.exec(s);
  if (!m) return null;
  const min = Number(m[1]);
  const max = Number(m[2]);
  const unit = /^ascii$/i.test(m[3] ?? m[4] ?? '') ? '' : m[3] ?? m[4] ?? '';
  const decimals = Math.max((m[1].split('.')[1] ?? '').length, (m[2].split('.')[1] ?? '').length);
  if (!(min < max) || (min >= 0 && !decimals && !unit)) return null;
  return { min, max, ...(unit ? { unit } : {}), ...(decimals ? { precision: decimals } : {}) };
}

/**
 * Options as charts print them: "0: Saw, 1: Square", "0=Off 1=On", "0-63: Off, 64-127: On". Each
 * `{ wire, label }`, the wire the first value of its span. Null unless the entries are most of the
 * text, so prose with a colon in it is not read as options.
 */
export function readOptions(text, { minimum = 2 } = {}) {
  const s = norm(text);
  const re = /([+-]?\d+)(?:\s*-\s*([+-]?\d+))?\s*[:=]\s*(.+?)(?=\s*[,;]\s*[+-]?\d+(?:\s*-\s*[+-]?\d+)?\s*[:=]|\s+[+-]?\d+(?:\s*-\s*[+-]?\d+)?\s*[:=]|\s*[,;]?\s*$)/g;
  const out = [];
  let covered = 0;
  let match;
  while ((match = re.exec(s))) {
    const label = match[3].replace(/[,;]\s*$/, '').trim();
    if (!/[^\s\p{P}]/u.test(label) || label.length > 80) return null;
    out.push({ wire: Number(match[1]), label, ...(match[2] != null ? { to: Number(match[2]) } : {}) });
    covered += match[0].length;
  }
  if (out.length < minimum) return null;
  return covered >= s.replace(/[,;\s]+$/, '').length * 0.8 ? out : null;
}

/**
 * "OFF, ON", "PATCH, SYSTEM, MIDI, USB": labels with no values, a comma between, or null. Not a line
 * of shown values ("-100.0 - 100.0 [cent]", "1 - 16"), which are what a value reads as, not names.
 */
function readLabelList(text) {
  const s = norm(text).replace(/\|/g, ' ').replace(/\s+/g, ' ').trim();
  if (!s || /^[+-]?\d+(?:\.\d+)?\s*-\s*[+-]?\d+/.test(s)) return null;
  const parts = s.split(/\s*,\s*/).filter(Boolean);
  if (!parts.length || parts.length > 64) return null;
  if (!parts.every((part) => part.length <= 24 && /[A-Za-z#&+-]/.test(part) && !/\s-\s|\d\s*-\s*\d/.test(part)
    && !ADDRESS_CELL.test(part) && !BIT_PATTERN.test(part))) return null;
  // One label alone is a word, which prose is full of: only in capitals, as a chart sets them.
  if (parts.length === 1 && (!/,\s*$/.test(s) && parts[0] !== parts[0].toUpperCase())) return null;
  return parts;
}

/** "Off/On", "Saw / Square / Triangle": labels with no values, or null. */
function readSlashOptions(text) {
  const s = norm(text);
  if (!s.includes('/') || /\d+\s*\/\s*\d+/.test(s) && !/[a-z]/i.test(s.replace(/\d+\s*\/\s*\d+/g, ''))) return null;
  const parts = s.split(/\s*\/\s*/);
  if (parts.length < 2 || parts.length > 32) return null;
  if (!parts.every((part) => part && part.length <= 20 && /[a-z]/i.test(part))) return null;
  return parts;
}

const ADDRESS_CELL = /^(?:[0-9a-f]{2}\s?){2,4}h?$/i;

// S4: the address a table prints beside a name, as a CANDIDATE (docs/design/tier-3-moonshots.md §1).
// Hex is the worst thing a picture can carry: O, I, l, S, Z and G are the glyphs 0, 1, 5, 2 and 6 are
// taken for, and no confidence score tells them apart. On a page read from a picture those are put
// back here, as the column's charset would; the column's order then checks every one of them
// (settleAddresses, below), and what it cannot vouch for is left out, with a note, never guessed.
const HEX_LOOK_ALIKES = { O: '0', o: '0', Q: '0', I: '1', l: '1', i: '1', '|': '1', S: '5', s: '5', Z: '2', z: '2', G: '6' };
const SCANNED_ADDRESS_CELL = /^(?:[0-9a-fA-FOoQIli|SsZzG]{2}\s?){2,4}[hH]?$/;

/**
 * "00 01", "0x10 00 01", "001Ah" or, from a picture, "O0 0l": `{ bytes, read, mended }` or null.
 * `mended`: the look-alike glyphs put back, [[read, now]]. Only on a page read from a picture: in a
 * text layer an O is what the manual printed. A byte over 7F is no SysEx address byte.
 */
export function readAddress(text, { scanned = false } = {}) {
  const read = norm(text);
  if (!(scanned ? SCANNED_ADDRESS_CELL : ADDRESS_CELL).test(read)) return null;
  // At least one real hex digit, or "SOS" and "lO1Z" are words.
  if (!/[0-9]/.test(read)) return null;
  const mended = [];
  const glyphs = [...read.replace(/[hH]$/, '').replace(/\s+/g, '')].map((ch) => {
    if (/[0-9a-fA-F]/.test(ch)) return ch.toUpperCase();
    const now = HEX_LOOK_ALIKES[ch];
    mended.push([ch, now]);
    return now;
  });
  const hex = glyphs.join('');
  if (hex.length % 2 || hex.length < 4 || hex.length > 8) return null;
  const bytes = hex.match(/../g).map((pair) => parseInt(pair, 16));
  if (bytes.some((b) => b > 0x7f)) return null;
  return { bytes, read, mended, scanned };
}

const addressHex = (bytes) => bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
/** An address as one number, each byte seven bits, as SysEx counts them. */
const addressValue = (bytes) => bytes.reduce((n, b) => n * 128 + b, 0);
const BIT_PATTERN = /^[01][01a-z]{3}\s?[01a-z]{4}$/;
const isBitPattern = (s) => BIT_PATTERN.test(norm(s)) && /[a-z]/.test(norm(s));
/**
 * A byte of a MIDI message in binary ("0kkk kkkk", "1011 nnnn"), however a picture gives it: "Okkk kkkk",
 * "101] nnnn", "Ovvy vvvv". Two groups of four, of noughts, ones and one letter, and what those are taken for.
 */
const isBits = (text) => {
  const s = norm(text);
  if (!/^\S{3,5}\s\S{3,5}$|^\S{7,8}$/.test(s)) return false;
  const chars = [...s.replace(/\s/g, '')];
  if (chars.length < 7 || chars.length > 9) return false;
  const bits = chars.filter((c) => /[01OoQIl|!\])}]/.test(c)).length;
  const counts = new Map();
  for (const c of chars) if (/[a-z]/.test(c)) counts.set(c, (counts.get(c) ?? 0) + 1);
  const most = Math.max(0, ...counts.values());
  return (/[01]/.test(s) && bits >= 7) || (most >= 3 && /^[01OoQIl|\])}]/.test(s) && bits + most >= chars.length - 2);
};
/**
 * A line of a scanned page that says what the bytes of a message are: "kkkkkkk = 12 - 108" and "where
 * nnnn + 1 = channel #" under it, or a byte table's row whose binary did not come through ("b  ?  Roland
 * ID #"). Not a parameter.
 */
const aboutBytes = (text) => /^\W*(?:where\s+)?([a-z])\w?\1{1,6}\w?\s*(?:=|\+)/.test(text)
  || /\b(?:device|model|roland|command)\W{0,2}\s?[1il]d\b|\baddress\s+[ml]sb\b|\bend\s*of\s*system\b/i.test(text);

/** The one-page MIDI Implementation Chart: what the synth sends and takes, a row a message type. */
const isImplementationChart = (page) => {
  const text = page.lines.map((line) => norm(line.text)).join(' ');
  return /implem\w*\s+chart|transmitted\s+recogni[sz]ed\s+remarks/i.test(text) && /basic\s.*channel/i.test(text) && /true\s*voice|remarks|aux\s*mes/i.test(text);
};
const isBorder = (text) => /^[\s+\-=_|.:*~]+$/.test(text);

function wordy(text) {
  const s = norm(text);
  const letters = s.match(/[a-z]/gi)?.length ?? 0;
  // Two letters, or a letter and a number ("M1", "X2": a macro, a pad).
  return (letters >= 2 || /^[a-z]\s?\d{1,2}$/i.test(s)) && !readRange(s) && !readControllerNumber(s) && !readOptions(s, { minimum: 1 }) && !isBitPattern(s) && !ADDRESS_CELL.test(s);
}

function looksLikeName(text) {
  const s = norm(text);
  if (!wordy(s) || s.length > 48) return false;
  if (s.split(' ').length > 7) return false;
  // Not a header word on its own is no test: "Destination" is a parameter as often as a column.
  if (/^(?:page|p\.)\s*\d+$/i.test(s)) return false;
  // A sentence, not a name: ends in a full stop after a long word run.
  // ("Wave sel." and "Samp. Instr. Sel." are abbreviated names.)
  if (/[a-z]{3,}\.$/i.test(s) && s.split(' ').length > 5) return false;
  return true;
}

function looksLikeHeading(line, bodySize) {
  const s = norm(line.text);
  if (line.cells.length > 2 || s.length < 2 || s.length > 48) return false;
  if (!/[a-z]{2,}/i.test(s) || readOptions(s, { minimum: 1 }) || readRange(s)) return false;
  const words = s.split(' ');
  if (words.length > 6 || /[.,;]$/.test(s)) return false;
  const letters = s.replace(/[^a-z]/gi, '');
  const capitals = letters.length >= 3 && letters === letters.toUpperCase();
  const larger = bodySize > 0 && line.size >= bodySize * 1.15;
  const numbered = /^\d+(?:\.\d+)*\.?\s+[a-z]/i.test(s);
  return capitals || larger || numbered;
}

const headingText = (s) => norm(s).replace(/^\d+(?:\.\d+)*\.?\s+/, '').replace(/\s*:$/, '');

function median(values) {
  if (!values.length) return 0;
  const sorted = [...values].sort((a, b) => a - b);
  return sorted[Math.floor(sorted.length / 2)];
}

/**
 * A header line's columns, or null: two or more cells naming columns, one of them a name or a CC.
 *
 * Under a control change chart's title (`ccContext`), a short cell with a C or a # in it, left of the
 * name column, is the CC column's header however it was read. Spelling out the recogniser's misreadings
 * of "CC#" did not end them (each face it was tried in found another: "CCit", "ccC#", and in Inter one
 * that left every number in a chart stuck to its name, "100 Tune"). Only there: a patch list's "No." is
 * not a controller, and a page that is not a CC chart keeps its unread header cell unread.
 */
function readHeader(cells, { ccContext = false } = {}) {
  if (cells.length < 2) return null;
  const columns = [];
  const unread = [];
  for (const cell of cells) {
    const type = headerType(cell.text);
    if (type) columns.push({ type, x0: cell.x0, x1: cell.x1 });
    else if (/\d/.test(cell.text)) return null;
    else unread.push(cell);
  }
  const nameColumn = columns.find((c) => c.type === 'name');
  if (ccContext && nameColumn && !columns.some((c) => c.type === 'cc')) {
    const cc = unread.find((cell) => cell.x1 <= nameColumn.x0 && cell.text.length <= 6 && /[c#]/i.test(cell.text));
    if (cc) columns.unshift({ type: 'cc', x0: cc.x0, x1: cc.x1 });
  }
  if (columns.length < 2 || !columns.some((c) => c.type === 'name' || c.type === 'cc')) return null;
  if (!columns.some((c) => c.type === 'name')) {
    // "CC#  Control  Range": the column a CC header leaves for the name.
    return null;
  }
  return columns;
}

/** Which header column a cell sits under: the one it overlaps most, else the nearest. */
function columnOf(cell, columns) {
  let best = null;
  let bestOverlap = 0;
  for (const column of columns) {
    const overlap = Math.min(cell.x1, column.x1) - Math.max(cell.x0, column.x0);
    if (overlap > bestOverlap) { best = column; bestOverlap = overlap; }
  }
  if (best) return best;
  const middle = (cell.x0 + cell.x1) / 2;
  return columns.reduce((near, column) => {
    const d = Math.abs((column.x0 + column.x1) / 2 - middle);
    return !near || d < near.d ? { column, d } : near;
  }, null)?.column ?? null;
}

/** Splits cells on the '|' an ASCII-art table draws its columns with, and drops its borders. */
function tableCells(cells) {
  const out = [];
  for (const cell of cells) {
    if (!cell.text.includes('|')) { out.push(cell); continue; }
    const perChar = (cell.x1 - cell.x0) / Math.max(1, cell.text.length);
    let from = 0;
    for (const piece of cell.text.split('|')) {
      const text = piece.trim();
      if (text && !isBorder(text)) {
        const at = from + piece.indexOf(text);
        out.push({ text, x0: cell.x0 + at * perChar, x1: cell.x0 + (at + text.length) * perChar });
      }
      from += piece.length + 1;
    }
  }
  return out;
}

/** A trailing "(0 - 127)" or "0-127" on a name, taken off as its range. */
function nameAndRange(text) {
  const s = norm(text);
  const m = /^(.*?[a-z].*?)\s+(\(?)\s*([+-]?\d+\s*(?:-|to|~)\s*[+-]?\d+)\s*\)?$/i.exec(s);
  if (m) {
    const range = readRange(m[3]);
    // "(0 - 7)" in brackets is a range; bare, only a wide one is: "Env 1-2" is a name.
    if (range && (m[2] || range.max - range.min >= 7)) return { name: m[1].trim(), range };
  }
  return { name: s, range: null };
}

/**
 * The candidates on a manual's pages. `{ rows, tables }`: each row `{ key, page, line, kind ('cc' or
 * 'name'), name, group, cc, range, options, description, table, text, bbox, notes, accepted }`.
 */
export function findCandidates(pages) {
  const rows = [];
  // A table of where each value sits in a dump ("3  0..127  -64..+63  Osc 1 Detune"): its rows read
  // by manualDump.js, each carrying its place; the lines they came from are not read again here.
  const fromDumps = dumpCandidates(pages ?? []);
  const dumpLines = new Set(fromDumps.map((row) => `${row.page}:${row.line}`));
  // A message diagram written down a table a byte a row (1111 0000  System Exclusive) is the format's,
  // read by manualFormat.js: its rows are bytes of a message, not parameters.
  const diagramLines = new Set();
  // A table whose rows are counted from their block's start ("0  WG Pitch Coarse  0 - 72"): its own
  // reader, which checks each row against the count (offsetTables.js).
  const counted = offsetCandidates(pages ?? []);
  for (const m of findMessages(pages ?? [])) {
    for (let l = m.line; l <= (m.lastLine ?? m.line); l += 1) diagramLines.add(`${m.page}:${l}`);
  }
  for (const at of byteTables(pages ?? []).taken) diagramLines.add(at);
  // An address map set in two columns is read a column at a time, and its blocks found: where each
  // starts, and which block each parameter row is in (addressMap.js). The tables of blocks are not
  // parameters.
  pages = (pages ?? []).map((page) => (page.imageOnly && !page.scanned ? page : { ...page, lines: addressColumns(page) }));
  const map = readAddressMap(pages);
  // The body's type size, from lines of several cells (a table's rows): headings are larger. Not
  // every line's, which a chart with a heading over each row would make the headings' own size.
  const allLines = (pages ?? []).flatMap((page) => page.lines);
  const rowLines = allLines.filter((line) => line.cells.length >= 2);
  const bodySize = median((rowLines.length ? rowLines : allLines).map((line) => line.size));
  const tables = new Set();
  let group = '';
  let table = '';
  let ccContext = false;
  let header = null;
  let quiet = 0;
  let previous = null;

  const setContext = (text) => {
    if (CC_CONTEXT.test(text)) { ccContext = true; return true; }
    if (OTHER_CONTEXT.test(text)) { ccContext = false; return true; }
    return false;
  };

  for (const page of pages ?? []) {
    // A picture is read only once its page has been read from the picture (manualScan.js).
    if (page.imageOnly && !page.scanned) { previous = null; continue; }
    const chart = isImplementationChart(page);
    let firstOnPage = true;
    for (const line of page.lines) {
      const text = norm(line.text);
      if (!text || isBorder(text)) continue;
      const key = lineKey(page.number, line);
      if (counted.claimed.has(`p${page.number}l${line.line}`)) { previous = null; header = null; quiet = 0; continue; }
      if (map.blockRows.has(key)) { previous = null; quiet = 0; continue; }
      const cells = tableCells(line.cells).map((cell) => ({ ...cell, text: norm(cell.text) })).filter((cell) => cell.text);
      if (!cells.length) continue;

      // A row of a MIDI message's bytes ("1011 nnnn  0000 0111  0vvv vvvv  Main Volume"), or of a byte
      // table ("d  0001 0100  Model-ID #"): what the message is, not a parameter.
      const bits = cells.map((cell) => isBits(cell.text));
      if (page.scanned && (bits.filter(Boolean).length >= 2 || bits[0] || (bits[1] && cells[0].text.length <= 3) || aboutBytes(text))) { previous = null; continue; }

      const columns = readHeader(cells, { ccContext });
      if (columns) {
        header = columns;
        if (columns.some((c) => c.type === 'cc')) ccContext = true;
        else if (columns.some((c) => c.type === 'address')) ccContext = false;
        quiet = 0;
        continue;
      }

      const scanned = !!page.scanned;
      // A value over several bytes ("#"): its address on its first line, its name beside a later one.
      const value = map.multi.get(key);
      if (value && value.nameKey !== key) { previous = null; continue; }
      const spread = value ? null : map.named.get(key);
      const row = spread ? multiByteRow(spread, scanned)
        : header ? rowUnderHeader(cells, header, { scanned }) : rowByLooks(cells, text, ccContext, { scanned });
      if (row && value) row.address = { bytes: value.address, read: value.read, mended: [], scanned };

      if (!row) {
        // Options on a line of their own continue the row above them.
        const more = readOptions(cells.map((c) => c.text).join(', '), { minimum: 1 });
        if (more && previous && previous.page === page.number && line.line - (previous.continuation ?? previous.line) <= 3) {
          previous.options = [...(previous.options ?? []), ...more];
          (previous.optionLines ??= [previous.firstOptions ?? '']).push(cells.map((c) => c.text).join(' '));
          previous.continuation = line.line;
          // The row's box takes in its option lines, so the page lights all of it.
          if (previous.bbox && line.bbox) {
            const [a0, b0, a1, b1] = previous.bbox;
            const [c0, d0, c1, d1] = line.bbox;
            previous.bbox = [Math.min(a0, c0), Math.min(b0, d0), Math.max(a1, c1), Math.max(b1, d1)];
          }
          continue;
        }
        // The value the synth shows, on a line of its own under the range sent ("-63 - +63").
        const shownHere = readShown(cells.map((c) => c.text).join(' '));
        if (shownHere && previous?.address && previous.range && !previous.shown && !previous.options && previous.page === page.number
          && line.line - (previous.continuation ?? previous.line) <= 2) {
          previous.shown = shownHere;
          previous.continuation = line.line;
          continue;
        }
        // Labels with no values, a comma between ("OFF, ON", "HOLD, MODULATION, VOLUME," wrapped over
        // lines): under an address table row with a range, matched to its values in order (settle).
        const labels = readLabelList(cells.map((c) => c.text).join(', '));
        if (labels && previous?.address && previous.range && !previous.options && previous.page === page.number
          && line.line - (previous.continuation ?? previous.line) <= 3) {
          previous.labels = [...(previous.labels ?? []), ...labels];
          previous.continuation = line.line;
          if (previous.bbox && line.bbox) {
            const [a0, b0, a1, b1] = previous.bbox;
            const [c0, d0, c1, d1] = line.bbox;
            previous.bbox = [Math.min(a0, c0), Math.min(b0, d0), Math.max(a1, c1), Math.max(b1, d1)];
          }
          continue;
        }
        // Anything else ends the row above: options below a line that was not read are not its.
        previous = null;
        if (looksLikeHeading({ ...line, cells }, bodySize)) {
          const title = headingText(text);
          // A chart's own title names the table, not a group of its rows.
          if (setContext(text)) { header = null; table = title; group = ''; } else group = title;
          quiet = 0;
          previous = null;
          continue;
        }
        // A chart's title in body type ("Control Change List"): a new table, its groups its own.
        if (setContext(text)) { table = headingText(text); header = null; group = ''; }
        quiet += 1;
        if (quiet >= 8) header = null;
        continue;
      }
      quiet = 0;
      const blockName = row.address ? map.blockOf.get(value || spread ? (value ?? spread).start : key) : null;
      // The chart's "Basic Channel  1-16" and "Note Number  0-127" are no parameters. A controller in it is.
      if (chart && row.cc == null) { previous = null; continue; }
      const bytes = value ?? spread;
      const block = blockName ? map.blocks.get(blockName) : null;
      if (block) row.group = block.name;
      const candidate = {
        key, page: page.number, line: line.line, ...(line.column ? { column: line.column } : {}),
        kind: row.cc != null ? 'cc' : 'name',
        name: row.name, group: row.group || group, cc: row.cc, range: row.range, options: row.options,
        slashOptions: row.slashOptions, description: row.description ?? '', table: table || group,
        text, bbox: line.bbox, notes: [...(row.notes ?? [])], accepted: true,
        ...(row.optionsText ? { firstOptions: row.optionsText } : {}),
        ...(row.address ? { address: row.address } : {}),
        ...(block ? { block: { name: block.name, base: block.base, stride: block.stride, instances: block.instances, note: block.note } } : {}),
        ...(bytes && row.address ? { spread: { bytes: bytes.bytes, nibbles: bytes.nibbles } } : {}),
      };
      if (firstOnPage && previous && previous.page === page.number - 1 && rows.length) {
        candidate.notes.push(`Continues the table from page ${previous.page}: check that no row was lost at the page break.`);
      }
      if (candidate.table) tables.add(candidate.table);
      rows.push(candidate);
      previous = candidate;
      firstOnPage = false;
    }
  }
  for (const row of rows) settle(row);
  const declared = settleAddresses(rows).filter((row) => !dumpLines.has(`${row.page}:${row.line}`)
    && !(row.cc == null && diagramLines.has(`${row.page}:${row.line}`)));
  markRepeats(declared);
  for (const row of [...counted.rows, ...fromDumps]) tables.add(row.table);
  return { rows: [...declared, ...counted.rows, ...fromDumps].sort((a, b) => a.page - b.page), tables: [...tables] };
}

function rowUnderHeader(cells, header, { scanned = false } = {}) {
  const by = {};
  for (const cell of cells) {
    const column = columnOf(cell, header);
    if (!column) continue;
    (by[column.type] ??= []).push(cell.text);
  }
  const nameText = (by.name ?? []).join(' ');
  if (!nameText || !looksLikeName(nameAndRange(nameText).name)) return null;
  const { name, range: nameRange } = nameAndRange(nameText);
  const ccText = (by.cc ?? []).join(' ');
  // "?": a number a picture of the page could not be read for certain (manualScan.js). The row is
  // still a row; only its number is wanting.
  const unread = ccText === '?';
  const cc = ccText && !unread ? readControllerNumber(ccText) : null;
  if (ccText && !cc && !unread) return null;
  // A chart may have a Range and a Values column both: each cell is read on its own, then joined.
  const valueCells = [...(by.range ?? []), ...(by.desc ?? [])];
  const range = valueCells.map(readRange).find(Boolean) ?? readRange((by.range ?? []).join(' ')) ?? nameRange;
  // A second range in the row is the value the synth shows for the one sent ("0..127  -64..+63").
  const rangeAt = valueCells.findIndex((t) => readRange(t));
  const shown = range ? valueCells.filter((_, k) => k !== rangeAt).map(readShown).find((r) => r && !(r.min === range.min && r.max === range.max)) ?? null : null;
  // One option in the cell is the first of a list the lines below carry on.
  const optionsText = valueCells.find((t) => readOptions(t, { minimum: 1 })) ?? '';
  const options = optionsText ? readOptions(optionsText, { minimum: 1 }) : readOptions(valueCells.join(', '));
  const slashOptions = options ? null : (valueCells.map(readSlashOptions).find(Boolean) ?? null);
  const description = (by.desc ?? []).filter((t) => !readOptions(t) && !readSlashOptions(t) && !readRange(t) && !readShown(t)).join(' ');
  if (cc == null && !range && !options && !slashOptions && !by.address && !unread) return null;
  const address = by.address ? readAddress(by.address.join(' '), { scanned }) : null;
  const notes = by.address && !address
    ? [`The address \u201c${by.address.join(' ')}\u201d could not be read as one: left out. Type it in from the page if the row needs it.`] : [];
  return { name, cc: cc?.n ?? null, range, ...(shown ? { shown } : {}), options, optionsText, slashOptions, group: (by.group ?? []).join(' '), description, address, notes };
}

function rowByLooks(cells, text, ccContext, { scanned = false } = {}) {
  let list = cells;
  const notes = [];
  // An address table: the address read as a candidate (S4), its bit pattern dropped, the name kept.
  // A "#" before the address is Roland's mark for a value over several bytes.
  const first = list[0].text.replace(/^#\s*/, '');
  const address = readAddress(first, { scanned });
  const addressRow = list.some((c) => isBitPattern(c.text)) || !!address;
  if (addressRow) list = list.filter((c, i) => !isBitPattern(c.text) && !(i === 0 && address));

  // "CC74 Cutoff" or "CC#74: Cutoff" in one cell.
  const joined = /^(?:cc\s*#?|#)\s*(\d{1,3})\s*[:\-.)]?\s+([a-z].*)$/i.exec(list[0]?.text ?? '');
  if (joined) list = [{ ...list[0], text: `CC${joined[1]}` }, { ...list[0], text: joined[2] }, ...list.slice(1)];

  let cc = null;
  let nameAt = 0;
  if (!addressRow) {
    for (let i = 0; i < Math.min(2, list.length); i += 1) {
      const n = readControllerNumber(list[i].text);
      if (n && (n.marked || ccContext)) { cc = n; nameAt = i === 0 ? 1 : 0; break; }
    }
  }
  if (cc && list.length === 1) return null;
  // Under a control change heading, "74 Filter Cutoff 0-127" set with single spaces in one cell.
  if (!cc && ccContext && list.length === 1) {
    const m = /^(\d{1,3})\s+([a-z].*?)(?:\s+(\(?[+-]?\d+\s*-\s*[+-]?\d+\)?))?$/i.exec(list[0].text);
    if (m && looksLikeName(m[2])) {
      return finishRow({ cc: Number(m[1]), name: m[2], range: m[3] ? readRange(m[3]) : null, notes });
    }
    return null;
  }
  const rest = cc ? list.filter((_, i) => i !== (nameAt === 1 ? 0 : 1)) : list;
  const nameIndex = rest.findIndex((c) => looksLikeName(nameAndRange(c.text).name));
  if (nameIndex < 0 || nameIndex > 1) return null;
  const { name, range: nameRange } = nameAndRange(rest[nameIndex].text);
  let range = nameRange;
  let options = null;
  let slashOptions = null;
  let optionsText = '';
  let description = '';
  let shown = null;
  for (const cell of rest.slice(nameIndex + 1)) {
    if (!range && readRange(cell.text)) range = readRange(cell.text);
    else if (range && !shown && readShown(cell.text)) shown = readShown(cell.text);
    else if (!options && readOptions(cell.text, { minimum: 1 })) { options = readOptions(cell.text, { minimum: 1 }); optionsText = cell.text; }
    else if (!options && !slashOptions && readSlashOptions(cell.text)) slashOptions = readSlashOptions(cell.text);
    else if (!description && wordy(cell.text)) description = cell.text;
  }
  // A group named in a cell before the name: "Filter  Cutoff  74".
  const before = rest.slice(0, nameIndex).filter((c) => wordy(c.text));
  if (cc == null && !range && !options && !slashOptions && !addressRow) return null;
  if (addressRow && cc == null && !range && !options && rest.length < 1) return null;
  if (!cc && !addressRow && rest.length < 2) return null;
  return finishRow({ cc: cc?.n ?? null, name, range, ...(shown ? { shown } : {}), options, optionsText, slashOptions, description, group: before[0]?.text ?? '', notes, addressRow, address });
}

/** A "#" value's row, from the name printed beside one of its later lines. */
function multiByteRow(value, scanned) {
  const { name, range } = nameAndRange(value.name);
  if (!looksLikeName(name)) return null;
  return finishRow({
    cc: null, name, range, options: null, description: '', group: '', notes: [],
    address: { bytes: value.address, read: value.read, mended: [], scanned },
  });
}

function finishRow(row) {
  if (row.addressRow && !row.address) row.notes.push('Read from an address table, whose address could not be read as one: the name only.');
  delete row.addressRow;
  if (!row.address) delete row.address;
  return row;
}

/** "Total Size" and its kin: not a parameter, the size the table declares for its block. */
const DECLARES_SIZE = /^(?:total\s*size|size|block\s*size|total)$/i;

/**
 * The addresses of each table checked against one another, in place; the rows returned without the
 * lines that only declare a size.
 *
 * An address column runs one way: each row's address is past the one above it. A row whose address
 * does not fit between its neighbours is a misprint or a misread, and which is not ours to say, so:
 *
 *   - From a picture, one look-alike glyph swapped (8 and B, 0 and D, 6 and b, 1 and 7) is tried, and
 *     taken only when exactly one swap fits. Said in the row's notes either way.
 *   - Otherwise the address is left out, with the printed one in a note. The name is still good.
 *
 * A table that declares its size ("Total Size 00 00 00 40") is checked against it too: an address at
 * or past the end of its own block is left out. Every address kept is a candidate, unverified like
 * the rest of what a manual says; Capture's dump confirms it.
 */
function settleAddresses(rows) {
  const SWAPS = { 8: ['B'], B: ['8'], 0: ['D'], D: ['0'], 6: ['B'], 1: ['7'], 7: ['1'] };
  // A block is in order on its own. An address map starts again for each block: under the block's
  // heading ("Patch Common", "Tone 1"), after a line declaring the block's size, or at 00 00 (which a
  // heading in body type, unseen as one, still leaves). Each block is checked alone.
  const out = [];
  const blocks = [];
  let block = null;
  let key = null;
  for (const row of rows) {
    const rowKey = `${row.table}\u0000${row.group}`;
    if (row.address && row.cc == null && DECLARES_SIZE.test(norm(row.name))) {
      // The size line ends its block; it carries no group of its own, so its table says whose it is.
      if (block && block.table === row.table) block.size = addressValue(row.address.bytes);
      block = null;
      continue;
    }
    out.push(row);
    if (!row.address) continue;
    if (!block || rowKey !== key || addressValue(row.address.bytes) === 0) {
      block = [];
      block.table = row.table;
      blocks.push(block);
      key = rowKey;
    }
    block.push(row);
  }
  const drop = (row, why) => {
    row.notes.push(`${why} \u201c${row.address.read}\u201d was left out: type it in from the page if the row needs it.`);
    delete row.address;
  };
  for (const table of blocks) {
    // The rows whose addresses run in order, as many as can: the longest increasing run through the
    // column. One misread row then stands out alone, rather than condemning the right row below it.
    const values = table.map((row) => addressValue(row.address.bytes));
    const longest = values.map(() => 1);
    const from = values.map(() => -1);
    values.forEach((v, i) => {
      for (let j = 0; j < i; j += 1) {
        if (values[j] < v && longest[j] + 1 > longest[i]) { longest[i] = longest[j] + 1; from[i] = j; }
      }
    });
    const inOrder = new Set();
    for (let i = longest.indexOf(Math.max(...longest)); i >= 0; i = from[i]) inOrder.add(i);
    table.forEach((row, i) => {
      if (inOrder.has(i)) return;
      const below = [...inOrder].filter((j) => j < i);
      const above = [...inOrder].filter((j) => j > i);
      const low = below.length ? values[Math.max(...below)] : -1;
      const high = above.length ? values[Math.min(...above)] : Infinity;
      const fits = (v) => v > low && v < high;
      // Only between two rows that are in order: at a block's end "anything larger" fits too much.
      if (row.address.scanned && below.length && above.length) {
        const hex = row.address.bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join('');
        const tries = new Set();
        [...hex].forEach((ch, at) => {
          for (const other of SWAPS[ch] ?? []) {
            const next = hex.slice(0, at) + other + hex.slice(at + 1);
            const bytes = next.match(/../g).map((pair) => parseInt(pair, 16));
            if (bytes.every((b) => b <= 0x7f) && fits(addressValue(bytes))) tries.add(next);
          }
        });
        if (tries.size === 1) {
          const [next] = tries;
          row.address.bytes = next.match(/../g).map((pair) => parseInt(pair, 16));
          row.notes.push(`The address read \u201c${row.address.read}\u201d is out of order with the rows around it; `
            + `${addressHex(row.address.bytes)}, one look-alike digit swapped, is the only reading that fits. Check it against the page.`);
          return;
        }
      }
      drop(row, 'The address is out of order with the rows around it, so');
    });
    if (Number.isFinite(table.size)) {
      for (const row of table) if (row.block) row.block.size = table.size;
      for (const row of table) {
        if (row.address && addressValue(row.address.bytes) >= table.size) {
          drop(row, `The table declares ${table.size} bytes and this address is past them, so`);
        }
      }
    }
  }
  for (const row of out) {
    if (!row.address) continue;
    if (row.address.mended.length) {
      row.notes.push(`The address was read \u201c${row.address.read}\u201d: ${row.address.mended.map(([a, b]) => `${a} as ${b}`).join(', ')}, as an address column only holds hex digits.`);
    }
    row.notes.push(`Address ${addressHex(row.address.bytes)}, as the table prints it: a candidate until a dump from the device confirms it.`);
    if (row.block) {
      const at = deviceAddress(row.block, row.address.bytes);
      row.notes.push(at ? `${describeBlock(row.block)} On the device: ${at}${row.block.instances > 1 ? ' in the first' : ''}.` : describeBlock(row.block));
    }
  }
  return out;
}

/** What the reader concluded about a row on its own, said in its notes; doubtful rows unticked. */
function settle(row) {
  // "(reserved)", "(reserve) <*>": an address the map keeps, not a parameter.
  if (/^\(?reserved?\)?(?:\s*<\*>)?$/i.test(norm(row.name))) {
    row.notes.push('A reserved address, not a parameter: left out.');
    row.accepted = false;
  }
  if (row.cc != null) {
    if (row.cc > 127) {
      row.notes.push(`${row.cc} is not a controller number (0-127): left out until you correct it.`);
      row.accepted = false;
    } else if (row.cc >= 120) {
      row.notes.push(`CC ${row.cc} is a channel mode message, not a sound parameter: left out.`);
      row.accepted = false;
    }
    if (!row.range) row.notes.push('No range printed: 0-127 assumed.');
  }
  if (row.slashOptions && !row.options) {
    const labels = row.slashOptions;
    const span = row.range ? row.range.max - row.range.min + 1 : null;
    if (span === labels.length) {
      row.options = labels.map((label, i) => ({ wire: row.range.min + i, label }));
    } else if (row.cc != null && labels.length === 2 && (!row.range || (row.range.min === 0 && row.range.max === 127))) {
      row.options = [{ wire: 0, label: labels[0] }, { wire: 64, label: labels[1] }];
      row.notes.push(`"${labels[0]}" below 64 and "${labels[1]}" from 64 assumed: the usual CC switch.`);
    } else if (!row.range && labels.length <= 16) {
      row.options = labels.map((label, i) => ({ wire: i, label }));
      row.notes.push(`Options printed without values: ${labels.map((_, i) => i).join(', ')} assumed.`);
    } else {
      row.description = [row.description, labels.join(' / ')].filter(Boolean).join(' \u00b7 ');
      row.notes.push(`Options ${labels.join(' / ')} could not be matched to values: kept in the description.`);
    }
  }
  delete row.slashOptions;
  if (row.labels && !row.options) {
    const span = row.range ? row.range.max - row.range.min + 1 : null;
    if (span === row.labels.length) {
      row.options = row.labels.map((label, i) => ({ wire: row.range.min + i, label }));
    } else {
      row.description = [row.description, row.labels.join(', ')].filter(Boolean).join(' \u00b7 ');
      row.notes.push(`${row.labels.length} labels for ${span} values: kept in the description, not matched to values.`);
    }
  }
  delete row.labels;
  if (row.options && !ascending(row.options) && row.optionLines?.length > 1) {
    // "0: ENGINE 1: MOTOR" printed one to a line is one option whose label has a number and a colon
    // in it, not two. Where reading each line as one option puts the values in order, that is it.
    const perLine = row.optionLines.map((t) => /^\s*([+-]?\d+)(?:\s*-\s*[+-]?\d+)?\s*[:=]\s*(.+)$/.exec(norm(t)));
    if (perLine.every(Boolean)) {
      const merged = perLine.map((m) => ({ wire: Number(m[1]), label: m[2].replace(/[,;]\s*$/, '').trim() }));
      if (ascending(merged)) {
        row.options = merged;
        row.notes.push('Each line read as one option: the labels have numbers and colons in them.');
      }
    }
  }
  delete row.optionLines;
  delete row.firstOptions;
  if (row.options && !ascending(row.options)) {
    row.notes.push('The option values are out of order: check that each label is on its own value.');
  }
  if (row.options) {
    const range = row.range;
    if (range && row.options.some((o) => o.wire < range.min || o.wire > range.max)) {
      row.notes.push('An option\'s value is outside the printed range: check both.');
    }
    const wires = row.options.map((o) => o.wire);
    if (new Set(wires).size !== wires.length) {
      row.notes.push('Two options share a value: check them.');
      row.accepted = false;
    }
  }
  if (row.continuation) delete row.continuation;
}

const ascending = (options) => options.every((o, i) => i === 0 || o.wire > options[i - 1].wire);

/** A row printed twice (a chart repeated in an appendix) is left unticked the second time. */
function markRepeats(rows) {
  const seen = new Map();
  const byCc = new Map();
  for (const row of rows) {
    const key = `${row.group.toLowerCase()}|${row.name.toLowerCase()}|${row.cc ?? ''}`;
    const first = seen.get(key);
    if (first) {
      row.notes.push(`Repeats page ${first.page}, line ${first.line}: left out.`);
      row.accepted = false;
      continue;
    }
    seen.set(key, row);
    if (row.cc != null && row.cc <= 127) {
      const other = byCc.get(row.cc);
      if (other && other.name.toLowerCase() !== row.name.toLowerCase()) {
        row.notes.push(`CC ${row.cc} is also "${other.name}" (page ${other.page}).`);
      } else byCc.set(row.cc, row);
    }
  }
}

// --- The model -------------------------------------------------------------------------------------

const slug = (s) => String(s ?? '').toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '') || 'parameter';

/** Unverified, imported: what every parameter from a manual is until the hardware says otherwise. */
const unverified = () => ({
  source: 'imported', verifiedRoundTrip: false, verifiedFullDump: false, verifiedOnHardware: null,
  confirmations: 0, contributors: [], importedFrom: 'manual',
});

/** The document a model's parameters cite: `{ file, sha256, title }` as `sources` lists one. */
function sourceEntry({ file = '', sha256 = '', title = '', pictures = [] } = {}) {
  const read = pictures.length
    ? ` ${pictures.length === 1 ? 'Page' : 'Pages'} ${listPages(pictures)} ${pictures.length === 1 ? 'was' : 'were'} a picture, read by OCR (S2).`
    : '';
  return {
    type: 'manual',
    ...(title ? { title } : {}),
    ...(file ? { file } : {}),
    ...(sha256 ? { sha256 } : {}),
    notes: `Read by the manual importer (S1): names, groups, option labels and CC numbers only.${read} Nothing in it is verified on hardware.`,
  };
}

/** Page numbers as a reader writes them: "3, 5-8 and 12". */
function listPages(numbers) {
  const sorted = [...new Set(numbers)].sort((p, q) => p - q);
  const spans = [];
  for (const n of sorted) {
    const last = spans[spans.length - 1];
    if (last && n === last[1] + 1) last[1] = n; else spans.push([n, n]);
  }
  const parts = spans.map(([a, b]) => (a === b ? `${a}` : `${a}-${b}`));
  return parts.length > 1 ? `${parts.slice(0, -1).join(', ')} and ${parts[parts.length - 1]}` : parts[0];
}

/**
 * How a manual's values are written into parameters, as From the manual decided them (step 3):
 * `shown` the value the synth shows, printed beside the one sent, kept as the parameter's display;
 * `long` how a value over two bytes that is not split in nibbles goes: 'u14' (seven bits a byte,
 * high first), 'u14-lsb' (low first), or null, read back only.
 */
export const VALUE_DEFAULTS = { shown: true, long: null };

function rowToParameter(row, doc, taken, values = VALUE_DEFAULTS) {
  const base = row.group ? `${slug(row.group)}.${slug(row.name)}` : slug(row.name);
  let id = base;
  for (let n = 2; taken.has(id); n += 1) id = `${base}-${n}`;
  taken.add(id);
  const options = (row.options ?? []).filter((o) => o.label);
  const isEnum = options.length >= 2;
  const range = row.range ?? (row.cc != null ? { min: 0, max: 127 } : null);
  const enumIds = new Set();
  const parameter = {
    id,
    name: row.name,
    ...(row.group ? { group: row.group } : {}),
    valueType: isEnum ? 'enum' : range && (range.min < 0 || (values.shown && row.shown && row.shown.min < 0)) ? 'signed' : 'continuous',
    ...(range ? { range: { min: range.min, max: range.max } } : {}),
    // What the synth shows for the value sent (61..67 shows -3..+3), read from beside or under it.
    // The same range with a unit ("5 - 300 BPM") is the unit alone.
    ...(values.shown && row.shown && range && !isEnum ? { display: row.shown.min === range.min && row.shown.max === range.max
      ? (row.shown.unit ? { format: 'number', unit: row.shown.unit } : undefined) : { format: 'number', ...row.shown } } : {}),
    ...(isEnum ? {
      enum: options.map((o) => {
        let optionId = slug(o.label);
        for (let n = 2; enumIds.has(optionId); n += 1) optionId = `${slug(o.label)}-${n}`;
        enumIds.add(optionId);
        return { id: optionId, label: o.label, wire: o.wire };
      }),
    } : {}),
    ...(row.cc != null ? { encoding: { type: 'u7' }, wires: [{ dir: 'write', msg: 'cc', cc: row.cc }] } : {}),
    // A dump table's NRPN column ("Param  NRPN  Range"): the number that sets the value live.
    ...(row.cc == null && row.nrpn != null ? { wires: [{ dir: 'write', msg: 'nrpn', nrpn: `${hex2(row.nrpn >> 7)} ${hex2(row.nrpn & 0x7f)}` }] } : {}),
    // S4: the table's address, relative to its block as the table prints it; the block's start is
    // its scope's base. No wire until the profile has the message that carries it (linkToFormat).
    ...(row.address ? { address: addressHex(row.address.bytes) } : {}),
    // A "#" value over several bytes: four bits a byte is Roland's nibbled value. Any other split is
    // not one the reader can name, so it is read back only, never sent as one byte.
    ...(row.address && row.spread ? (row.spread.nibbles
      ? { encoding: { type: 'nibbles', bytes: row.spread.bytes }, size: row.spread.bytes }
      : values.long && row.spread.bytes === 2 ? { encoding: { type: values.long }, size: 2 }
        : { size: row.spread.bytes, wires: [] }) : {}),
    access: { read: false, write: row.cc != null || row.nrpn != null },
    ...(row.description ? { description: row.description } : {}),
    source: { doc, page: row.page, line: row.line, ...(row.table ? { table: row.table } : {}) },
    provenance: unverified(),
    ui: { preferredComponent: isEnum ? 'Combobox' : 'Knob' },
  };
  return parameter;
}

/** A scope's kind from its block's name: only a label, the engine does not read it. */
function scopeKind(block) {
  const n = block.name.toLowerCase();
  if (block.instances > 1) return /key|drum/.test(n) ? 'drumMap' : /tone|partial|osc/.test(n) ? 'tone' : 'part';
  if (/system|setup|global/.test(n)) return 'global';
  if (/effect|fx|reverb|delay|chorus|distortion|flanger|phaser|\beq\b|comp/.test(n)) return 'effect';
  return 'patch';
}

/**
 * The scope a row goes in: its address map block's (made if the model has none like it, with the
 * block's start as its base), or `global`.
 */
function scopeFor(scopes, row) {
  const block = row.address && row.block;
  if (!block) return (scopes.global ??= { kind: 'global', label: 'Parameters', instances: 1, parameters: [] });
  const want = {
    kind: scopeKind(block), label: block.name,
    ...(block.base ? { base: block.base } : {}),
    ...(block.stride ? { stride: block.stride } : {}),
    instances: block.instances,
  };
  // The block's length as the map declares it ("Total Size"), in its addresses' width: its dump's.
  const size = Number.isFinite(block.size) && block.base ? sevenBitHex(block.size, block.base.split(/\s+/).length) : null;
  const key = slug(block.name);
  for (let n = 1; ; n += 1) {
    const at = n === 1 ? key : `${key}-${n}`;
    const scope = scopes[at];
    if (!scope) return (scopes[at] = { ...want, ...(size ? { size } : {}), parameters: [] });
    if (scope.label === want.label && scope.base === want.base && scope.stride === want.stride
      && (scope.instances ?? 1) === want.instances) {
      scope.parameters ??= [];
      if (size && !scope.size) scope.size = size;
      return scope;
    }
  }
}

const PLACEHOLDERS = new Set(['$address', '$encodedValue', '$deviceId', '$modelId', '$checksum']);

/**
 * The message that writes one value to an address: a SysEx shape with `$address` and
 * `$encodedValue` and nothing else to fill but the device's IDs and a checksum. A shape named `dt1`
 * first (Roland's, and what a parameter with an address uses unless told otherwise). Null if none.
 */
export function changeShape(model) {
  const shapes = (model?.messageShapes ?? []).filter((shape) => shape?.kind === 'sysex' && Array.isArray(shape.template));
  const fits = shapes.filter((shape) => {
    const named = shape.template.filter((t) => typeof t === 'string' && t.startsWith('$'));
    return named.includes('$address') && named.includes('$encodedValue') && named.every((t) => PLACEHOLDERS.has(t));
  });
  return fits.find((shape) => shape.id === 'dt1') ?? fits[0] ?? null;
}

/**
 * The parameters read from a manual's address map, sent through the profile's change message: in
 * place, on `model`, its change shape looked for in `merged` (the model with what it inherits). Only
 * a parameter whose block's start the map gave, and not one already sent another way or read back
 * only. A shape named `dt1` needs no wire (a parameter with an address uses it); any other is named.
 * The number linked.
 */
export function linkToFormat(model, merged = model) {
  const shape = changeShape(merged);
  if (!shape) return 0;
  let linked = 0;
  for (const scope of Object.values(model?.scopes ?? {})) {
    if (!scope.base) continue;
    for (const p of scope.parameters ?? []) {
      if (!p.address || p.provenance?.importedFrom !== 'manual' || p.access?.write || p.wires) continue;
      p.access = { ...(p.access ?? {}), write: true };
      if (shape.id !== 'dt1') p.wires = [{ dir: 'write', msg: 'sysex', shape: shape.id }];
      linked += 1;
    }
  }
  return linked;
}

const hex2 = (n) => n.toString(16).toUpperCase().padStart(2, '0');

/** `n` as `width` seven-bit bytes, high first, as an address map writes a size: 61, 4 -> "00 00 00 3D". */
function sevenBitHex(n, width) {
  const out = [];
  for (let i = 0; i < width; i += 1) { out.unshift(hex2(n % 128)); n = Math.floor(n / 128); }
  return out.join(' ');
}

const sysexShapes = (model) => (model?.messageShapes ?? []).filter((shape) => shape?.kind === 'sysex' && Array.isArray(shape.template));
const named = (shape) => shape.template.filter((t) => typeof t === 'string' && t.startsWith('$'));

/**
 * The message a block arrives in, whole: a bulk dump's shape (`$size`, the byte count, before
 * `$address` and the data: Yamaha's), else the change message (a Roland DT1 carries a whole block as
 * well as one value). Null if the profile has neither.
 */
export function blockShape(model) {
  const bulk = sysexShapes(model).find((shape) => {
    const n = named(shape);
    return n.includes('$size') && n.includes('$address') && n.includes('$encodedValue')
      && n.every((t) => t === '$size' || PLACEHOLDERS.has(t));
  });
  return bulk ?? changeShape(model);
}

/**
 * The message that asks for a block: a shape with `$address` and no data. One with `$size` first
 * (a Roland RQ1 asks for so many bytes); else, of several, the one whose device byte is the dump's
 * plus 20 (Yamaha's bulk request, 2n, to its bulk dump's 0n; 3n asks for one parameter).
 */
export function blockRequestShape(model, dumpShape) {
  const asks = sysexShapes(model).filter((shape) => {
    const n = named(shape);
    return n.includes('$address') && !n.includes('$encodedValue') && n.every((t) => t === '$size' || PLACEHOLDERS.has(t));
  });
  const sized = asks.find((shape) => shape.template.includes('$size'));
  if (sized) return sized;
  const device = dumpShape?.template?.[2];
  if (asks.length > 1 && /^[0-7][0-9A-F]$/i.test(device ?? '')) {
    const bulk = asks.find((shape) => /^[0-9A-F]{2}$/i.test(shape.template[2]) && parseInt(shape.template[2], 16) === parseInt(device, 16) + 0x20);
    if (bulk) return bulk;
  }
  return asks[0] ?? null;
}

/**
 * The block dump's framing for a block starting at `address` (its bytes, hex) of `size` bytes: the
 * shape's bytes up to the data, with the address (and a bulk dump's byte count, two seven-bit bytes)
 * written in, where the data starts, and the checksum's range in it. Null when the shape asks for an
 * ID the profile has not got.
 */
export function blockFrame(shape, address, size, modelId) {
  const modelBytes = modelId ? modelId.split(/\s+/).filter(Boolean) : null;
  const prefix = [];
  const at = {};
  for (const token of shape.template) {
    if (token === '$encodedValue') break;
    at[token] = prefix.length;
    if (token === '$modelId') { if (!modelBytes) return null; prefix.push(...modelBytes); }
    else if (token === '$address') prefix.push(...address.split(/\s+/));
    else if (token === '$size') prefix.push(...sevenBitHex(size, 2).split(' '));
    else if (token === '$checksum') return null;
    else prefix.push(token);
  }
  const offset = prefix.length;
  const after = shape.template.slice(shape.template.indexOf('$encodedValue') + 1);
  const hasSum = after.includes('$checksum') && shape.checksum && shape.checksum.type !== 'none';
  const from = hasSum ? (shape.checksum.from === '$encodedValue' ? offset : at[shape.checksum.from]) : null;
  return {
    prefix,
    payload: { offset, size },
    ...(hasSum && from != null ? { checksum: { type: shape.checksum.type, fromOffset: from, toOffset: offset + size - 1, byteOffset: offset + size } } : {}),
    bytes: offset + size + (hasSum ? 1 : 0) + 1,
  };
}

/**
 * A dump for each block of the manual's address map the profile places parameters in (a scope with
 * a `base`), in place on `model`, once the profile has the message a block arrives in (blockShape,
 * looked for in `merged`): framed at the block's start, as long as the map declares it ("Total
 * Size"), else as far as its last parameter reaches; each parameter at its address; one dump an
 * instance (Tone 1, Tone 2...). With the request that asks for it, where the profile has one. A block
 * the profile already frames the same is left to it; one framed before (`manualBlock`) gets the
 * parameters added since. `{ framed, notes }`.
 */
export function blockDumps(model, merged = model, { declared = [] } = {}) {
  const shape = blockShape(merged);
  const notes = [];
  if (!shape) return { framed: 0, notes };
  const ask = blockRequestShape(merged, shape);
  const modelId = model.modelId ?? merged?.modelId ?? null;
  let framed = 0;
  model.dumps ??= [];
  model.requests ??= [];
  const filled = (prefix) => prefix.flatMap((t) => (t === '$modelId' && modelId ? modelId.split(/\s+/) : [t])).join(' ').toUpperCase();
  const toValue = (hex) => addressValue(hex.split(/\s+/).map((b) => parseInt(b, 16)));
  // A dump framed already: the profile's own (or its family's), or one of these framed another way.
  const framedAlready = (prefix, marker) => [...(merged?.dumps ?? []), ...model.dumps]
    .some((d) => d.manualBlock !== marker && d.message?.matcher?.prefix && filled(d.message.matcher.prefix) === filled(prefix));
  const place = ({ marker, label, name, frame, layout, address, size, width }) => {
    let dump = model.dumps.find((d) => d.manualBlock === marker);
    if (!dump) {
      const taken = new Set(model.dumps.map((d) => d.id));
      let id = label;
      for (let n = 2; taken.has(id); n += 1) id = `${label}-${n}`;
      dump = { id, manualBlock: marker };
      model.dumps.push(dump);
    }
    Object.assign(dump, {
      name,
      kind: 'patch',
      message: {
        matcher: { prefix: frame.prefix, suffix: ['F7'] },
        payload: frame.payload,
        ...(frame.checksum ? { checksum: frame.checksum } : {}),
        completion: { messages: 1, bytes: frame.bytes },
      },
      layout,
      ...(layout.length ? {} : { frameOnly: true }),
      provenance: unverified(),
    });
    if (layout.length) delete dump.frameOnly;
    if (ask) {
      const id = `request-${dump.id}`;
      const request = {
        id, name: `Request ${dump.name}`, shape: ask.id, address,
        ...(ask.template.includes('$size') ? { size: sevenBitHex(size, width) } : {}),
        response: { kind: 'bulkDump', dump: dump.id },
      };
      const index = model.requests.findIndex((r) => r.id === id);
      if (index >= 0) model.requests[index] = request; else model.requests.push(request);
      dump.request = id;
    }
    framed += 1;
  };
  for (const [key, scope] of Object.entries(model.scopes ?? {})) {
    if (!scope.base) continue;
    const params = (scope.parameters ?? []).filter((p) => p.address && p.provenance?.importedFrom === 'manual');
    if (!params.length) continue;
    const at = (p) => toValue(p.address);
    // Two parameters on one byte: rows of another block read into this one. Not framed until fixed.
    const seen = new Set();
    const twice = params.find((p) => {
      for (let b = at(p); b < at(p) + (p.size ?? 1); b += 1) {
        if (seen.has(b)) return true;
        seen.add(b);
      }
      return false;
    });
    if (twice) {
      notes.push(`${scope.label}: ${twice.name ?? twice.id} shares address ${twice.address} with another parameter, so no dump is framed for it. Check which block each row belongs to.`);
      continue;
    }
    const reach = Math.max(...params.map((p) => at(p) + (p.size ?? 1)));
    const declaredSize = scope.size ? toValue(scope.size) : null;
    const size = declaredSize ?? reach;
    if (declaredSize == null) notes.push(`${scope.label}: the map gives no size, so its dump is framed as far as its last parameter (${size} bytes).`);
    const width = scope.base.split(/\s+/).length;
    const count = scope.instances ?? 1;
    const stride = scope.stride ? toValue(scope.stride) : 0;
    const base = toValue(scope.base);
    for (let i = 0; i < count; i += 1) {
      const address = sevenBitHex(base + stride * i, width);
      const frame = blockFrame(shape, address, size, modelId);
      if (!frame) { notes.push(`${scope.label}: the dump needs the model ID, which the profile has not got yet.`); break; }
      const marker = `${key}#${i}`;
      if (framedAlready(frame.prefix, marker)) continue;
      const label = count > 1 ? `${key}${i + 1}` : key;
      // A value split some way the reader cannot name is read back only: not laid out.
      const layout = params
        .filter((p) => p.encoding || (p.size ?? 1) === 1)
        .map((p) => ({ param: `${label}.${p.id}`, offset: at(p) }))
        .filter((e) => e.offset < size)
        .sort((a, b) => a.offset - b.offset);
      place({ marker, label, name: count > 1 ? `${scope.label} ${i + 1}` : scope.label, frame, layout, address, size, width });
    }
  }
  // The blocks a bulk dump table lists (readBlockTable), framed with no layout where no address map
  // gave their parameters: a dump the device can be asked for, and Capture can learn from.
  for (const block of declared) {
    const width = block.base.split(/\s+/).length;
    const stride = block.stride ? toValue(block.stride) : 0;
    for (let i = 0; i < (block.instances ?? 1); i += 1) {
      const address = sevenBitHex(toValue(block.base) + stride * i, width);
      const frame = blockFrame(shape, address, block.size, modelId);
      if (!frame) { notes.push(`${block.name}: the dump needs the model ID, which the profile has not got yet.`); break; }
      const marker = `table:${block.page}:${block.line}#${i}`;
      if (framedAlready(frame.prefix, marker)) continue;
      const label = slug(block.instances > 1 ? `${block.name} ${i + 1}` : block.name);
      place({ marker, label, name: block.instances > 1 ? `${block.name} ${i + 1}` : block.name, frame, layout: [], address, size: block.size, width });
    }
  }
  if (!model.dumps.length) delete model.dumps;
  if (!model.requests.length) delete model.requests;
  return { framed, notes };
}

/**
 * Each place a row read from a dump table has (`row.dump`), laid out in the model's dumps for that
 * table, in place: in every dump that names the table (`manualTable`), or in one made to hold it until
 * the manual's dump message is added (manualFormat.js fills in its framing). `placed`: `[{ row, param }]`,
 * `param` the resolved id the layout names. The number laid out.
 */
export function layDumps(model, placed, doc = 0) {
  let laid = 0;
  model.dumps ??= [];
  for (const { row, param } of placed) {
    if (!row.dump) continue;
    let dumps = model.dumps.filter((d) => d.manualTable === row.dump.table);
    if (!dumps.length) {
      const taken = new Set(model.dumps.map((d) => d.id));
      const base = slug(row.dump.title || 'dump');
      let id = base;
      for (let n = 2; taken.has(id); n += 1) id = `${base}-${n}`;
      const made = { id, name: row.dump.title || 'Dump', kind: 'patch', manualTable: row.dump.table, source: { doc, page: row.page }, layout: [], provenance: unverified() };
      model.dumps.push(made);
      dumps = [made];
    }
    for (const dump of dumps) {
      dump.layout ??= [];
      if (dump.layout.some((e) => e.param === param)) continue;
      dump.layout.push({ param, offset: row.dump.offset, ...(row.dump.size ? { size: row.dump.size } : {}), ...(row.dump.codec ? { codec: row.dump.codec } : {}) });
      laid += 1;
    }
  }
  for (const dump of model.dumps) {
    dump.layout?.sort((a, b) => a.offset - b.offset);
    if (dump.message) trimLayout(dump);
  }
  return laid;
}

/** The key a scope has in the model, for a parameter's resolved id ("global.osc-1-detune"). */
const scopeKeyOf = (scopes, scope) => Object.keys(scopes).find((k) => scopes[k] === scope);

/**
 * A row of a block that comes several times (a patch's partials, placed unevenly): a row for each, in
 * the block it is in there.
 */
const atEachPlace = (row) => (row.places?.length ? row.places.map((place) => ({ ...row, group: row.group === row.table ? place.name : row.group, block: place })) : [row]);

const acceptedRows = (rows) => (rows ?? []).filter((row) => row.accepted && norm(row.name) && !(row.cc != null && row.cc > 127)).flatMap(atEachPlace);

/**
 * The accepted rows as a new DPD model: `{ ok, profile, summary: { cameThrough, needsYou }, errors }`.
 * `source`: `{ label, file, sha256, title }`, the device's name and the document it was read from.
 */
export function candidatesToModel(rows, { label = '', file = '', sha256 = '', title = '', pictures = [], values = VALUE_DEFAULTS } = {}) {
  const chosen = acceptedRows(rows);
  const taken = new Set();
  const scopes = { global: { kind: 'global', label: 'Parameters', instances: 1, parameters: [] } };
  const placed = [];
  for (const row of chosen) {
    const scope = scopeFor(scopes, row);
    const parameter = rowToParameter(row, 0, taken, values);
    scope.parameters.push(parameter);
    if (row.dump) placed.push({ row, param: `${scopeKeyOf(scopes, scope)}.${parameter.id}` });
  }
  if (!scopes.global.parameters.length && Object.keys(scopes).length > 1) delete scopes.global;
  const name = norm(label) || norm(title) || String(file).replace(/\.[^.]+$/, '') || 'Device from its manual';
  const profile = {
    schemaVersion: 1,
    id: `imported.manual.${slug(name)}`,
    version: '0.1.0',
    kind: 'model',
    label: name,
    sources: [sourceEntry({ file, sha256, title, pictures })],
    scopes,
    provenance: unverified(),
    completeness: 'structural-only',
  };
  if (placed.length) layDumps(profile, placed, 0);
  const { ok, errors } = validateProfile(profile);
  return { ok, profile, summary: summarise(chosen), errors };
}

/**
 * The accepted rows added to a model already open, as a copy: each to its address map block's scope,
 * or to `global` (made if it has none), the document appended to its sources. A row whose name the
 * model already has is not added: in its block, for a row in one; anywhere, for the rest. Rows whose
 * block's start is known are then sent through the change message `merged` (the model with what it
 * inherits) has, if any (linkToFormat). `{ ok, model, added, skipped, linked, errors }`.
 */
export function addCandidatesToModel(model, rows, source = {}, { merged = null, values = VALUE_DEFAULTS } = {}) {
  const next = JSON.parse(JSON.stringify(model ?? {}));
  next.sources = [...(next.sources ?? []), sourceEntry(source)];
  const doc = next.sources.length - 1;
  next.scopes ??= {};
  // By name; a row in an address map block by its name within that block, as a "Level" is in many.
  const existing = new Set();
  const taken = new Set();
  // A parameter of a scope of one, by name and group: a dump table's row names it in the layout.
  const known = new Map();
  const nameOf = (name) => norm(name).toLowerCase();
  for (const [key, scope] of Object.entries(next.scopes)) {
    for (const p of scope.parameters ?? []) {
      existing.add(nameOf(p.name ?? p.id));
      existing.add(`${nameOf(scope.label)}\u0000${nameOf(p.name ?? p.id)}`);
      taken.add(p.id);
      if ((scope.instances ?? 1) === 1) known.set(`${nameOf(p.group)}\u0000${nameOf(p.name ?? p.id)}`, `${key}.${p.id}`);
    }
  }
  let added = 0;
  let skipped = 0;
  const placed = [];
  for (const row of acceptedRows(rows)) {
    const name = row.address && row.block ? `${nameOf(row.block.name)}\u0000${nameOf(row.name)}`
      : row.dump && row.group ? `${nameOf(row.group)}\u0000${nameOf(row.name)}` : nameOf(row.name);
    if (existing.has(name)) {
      skipped += 1;
      // Already in the profile: its place in the dump is still the table's to give.
      const id = row.dump && known.get(`${nameOf(row.group)}\u0000${nameOf(row.name)}`);
      if (id) placed.push({ row, param: id });
      continue;
    }
    existing.add(name);
    const scope = scopeFor(next.scopes, row);
    const parameter = rowToParameter(row, doc, taken, values);
    scope.parameters.push(parameter);
    if (row.dump) placed.push({ row, param: `${scopeKeyOf(next.scopes, scope)}.${parameter.id}` });
    added += 1;
  }
  const laid = placed.length ? layDumps(next, placed, doc) : 0;
  // Sent through the change message the profile already has, its own or one it inherits, and each
  // block of the address map framed as the dump it arrives in.
  const linked = linkToFormat(next, merged ?? next);
  const blocks = blockDumps(next, { ...(merged ?? next), modelId: next.modelId ?? merged?.modelId, messageShapes: [...(next.messageShapes ?? []), ...(merged?.messageShapes ?? [])] });
  const { ok, errors } = validateProfile(next);
  return { ok, model: next, added, skipped, linked, laid, blocks: blocks.framed, blockNotes: blocks.notes, errors };
}

function summarise(rows) {
  const cc = rows.filter((row) => row.cc != null).length;
  const addresses = rows.filter((row) => row.address).length;
  const withOptions = rows.filter((row) => (row.options?.length ?? 0) >= 2).length;
  const groups = new Set(rows.map((row) => row.group).filter(Boolean)).size;
  return {
    cameThrough: [
      `${rows.length} parameter names`,
      `${groups} groups`,
      `${cc} CC numbers`,
      `${withOptions} parameters with option labels`,
      ...(addresses ? [`${addresses} SysEx addresses, as candidates`] : []),
    ],
    needsYou: [
      'Confirm each parameter on the hardware: nothing read from a manual is verified',
      addresses ? 'The SysEx message itself (its header and checksum), encodings and dumps: a dump from the device confirms the addresses'
        : 'SysEx addresses, encodings and dumps',
      ...(rows.length > cc ? [`${rows.length - cc} names with no CC: their messages come from the hardware`] : []),
    ],
  };
}

/** A file's SHA-256 as hex, so the model says exactly which document it was read from. */
export async function sha256Hex(bytes) {
  const subtle = globalThis.crypto?.subtle;
  if (!subtle) return '';
  const digest = await subtle.digest('SHA-256', bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes ?? []));
  return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, '0')).join('');
}
