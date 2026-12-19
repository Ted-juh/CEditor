// manualFormat.js — how a device's SysEx messages are built, read from its manual (From the manual).
//
// A manual explains its message format before its parameter tables: a byte diagram for each kind of
// message (F0H 41H dev 14H 12H aaH bbH ccH ddH ... eeH sum F7H), a table of commands, a model ID, and
// a paragraph on how the checksum is worked out, often with a printed example message. The parameter
// reader (manualImport.js) takes the tables; this takes the format, and does not try to understand the
// prose. It reads what has a fixed shape (the diagrams and the example messages) and lets evidence
// decide the rest:
//
//   - A diagram becomes a message template in the profile's own words ($deviceId, $address,
//     $encodedValue, $size, $checksum), with the manufacturer, model ID and command bytes it prints,
//     and the address width it shows: the placeholders before the data's run (aaH bbH ccH, then ddH
//     ... eeH, is three).
//   - The checksum is not taken from the paragraph. Every algorithm utils/checksums.js knows is tried
//     on each printed example, over the range its diagram gives (from the address to the end of the
//     data); the one that gives the printed checksum is the answer, with the example as its proof.
//     The paragraph's words (two's complement, exclusive OR, lower 7 bits) only rank the guesses when
//     a manual prints no example, and then the answer says it is only a guess.
//
// Everything here is a candidate, with its page and line, as every other thing read from a manual is:
// the synth answering a message built from it is what confirms it (the design's rule, tier-3-moonshots
// §1). A checksum fitted by a printed example is proven arithmetic, not a proven device.

import { CHECKSUM_ALGORITHMS, computeChecksum } from './checksums.js';
import { validateProfile } from '../generated/dpd/validate.mjs';
import { blockDumps, linkToFormat } from './manualImport.js';
import { readDumps, readPacking, trimLayout } from './manualDump.js';
import { byteTables } from './byteTables.js';

const validate = (model) => { const { ok, errors } = validateProfile(model); return { ok, errors }; };

/** The checksum types a profile can hold (dpd.schema.json), and what each catalogue id is called there. */
const PROFILE_CHECKSUM = { 'roland-7bit': 'roland-7bit', 'sum-7bit': 'sum-7bit', 'xor-7bit': 'xor' };

/** Manufacturer IDs a manual's diagram is most likely to carry, for naming what was read. */
export const MANUFACTURERS = {
  '01': 'Sequential', '04': 'Moog', '06': 'Lexicon', '07': 'Kurzweil', '0F': 'Ensoniq', '10': 'Oberheim',
  '18': 'E-mu', '3E': 'Waldorf', '40': 'Kawai', '41': 'Roland', '42': 'Korg', '43': 'Yamaha', '44': 'Casio',
  '47': 'Akai', '7D': 'Non-commercial', '7E': 'Universal (non-real-time)', '7F': 'Universal (real-time)',
  '00 20 29': 'Novation', '00 20 3C': 'Elektron', '00 20 32': 'Behringer', '00 20 6B': 'Arturia', '00 21 1D': 'Arturia',
  '00 00 0E': 'Alesis', '00 01 05': 'Sequential', '00 20 33': 'Access', '00 21 27': 'Expert Sleepers',
};

const hex2 = (n) => n.toString(16).toUpperCase().padStart(2, '0');
const CHECKSUM_WORDS = /^(?:sum|chksum|chksm|chk|checksum|cs|check|ck|cks)$/i;
const MORE = /^(?:\.{2,}|\u2026|:|~|-{2,}|etc\.?)$/;

/**
 * One byte of a diagram or an example, as a manual prints it: F0H, 41h, 0x41, 41, 0nH (a channel in
 * the low nibble), 3g (Korg's global channel), aaH (a placeholder: no data byte is 80 or more, so a
 * two-letter hex word above 7F names a byte rather than giving one), sum, dev, ..., or an 8-bit binary
 * column (11110000, 0001nnnn). Null for anything else.
 */
export function readByteToken(raw) {
  let t = String(raw ?? '').trim().replace(/[,;]+$/, '').replace(/^[(\[]|[)\]]$/g, '');
  if (!t) return null;
  if (MORE.test(t)) return { kind: 'more', text: t };
  // A block named in place of its bytes (--SDATA--, <data>): a run of data.
  if (/^(?:-{1,3}[A-Za-z]{2,}-{1,3}|<[A-Za-z ]{2,}>)$/.test(t)) return { kind: 'placeholder', name: 'data', text: t, block: true };
  if (CHECKSUM_WORDS.test(t)) return { kind: 'checksum', text: t };
  if (/^[01a-z]{8}$/.test(t) && (t.match(/[01]/g) ?? []).length >= 3 && /^[01]/.test(t)) {
    if (/^[01]{8}$/.test(t)) return { kind: 'byte', value: parseInt(t, 2), text: t };
    if (/^[01]{4}[a-z]{4}$/.test(t)) return { kind: 'nibble', high: parseInt(t.slice(0, 4), 2) << 4, name: t[4], text: t };
    return { kind: 'placeholder', name: t.replace(/[01]/g, '').slice(0, 2), text: t };
  }
  if (/^0[a-z]{7}$/.test(t)) return { kind: 'placeholder', name: t.slice(1, 3), text: t };
  t = t.replace(/^(?:0x|\$)/i, '');
  const bare = /^[0-9A-Za-z]{2}[Hh]$/.test(t) ? t.slice(0, 2) : t;
  if (/^[0-9A-F]{2}$/.test(bare)) {
    const value = parseInt(bare, 16);
    if (value <= 0x7f || value === 0xf0 || value === 0xf7) return { kind: 'byte', value, text: raw };
    return { kind: 'placeholder', name: bare.toLowerCase(), text: raw };
  }
  if (/^[0-9A-F][g-z]$/.test(bare)) return { kind: 'nibble', high: parseInt(bare[0], 16) << 4, name: bare[1], text: raw };
  // Two letters name a byte when they carry an H or a $ (ssH, $xx), or double a letter (aa, nn): a bare
  // pair of letters is otherwise a word (to, be, of).
  if (/^[a-z]{2}$/i.test(bare)) return { kind: 'placeholder', name: bare.toLowerCase(), text: raw, bare: bare === t && !/^\$/.test(String(raw).trim()) };
  // A binary column's twin in letters (aaaaaaa beside 0aaaaaaa).
  if (/^([a-z])\1{6}$/.test(bare)) return { kind: 'placeholder', name: bare.slice(0, 2), text: raw };
  if (/^(?:dev|devid|id|mdl|model|cmd)$/i.test(bare)) return { kind: 'placeholder', name: bare.toLowerCase(), text: raw };
  return null;
}

// A table's ruling (| and +---+) is not part of a byte, and binary is often printed in nibbles (1111 0000).
const tokensOf = (text) => String(text ?? '')
  .replace(/[|]|\+-[-+]*\+?/g, ' ')
  .replace(/\b([01][01a-z]{3}) ([01a-z]{4})\b/g, '$1$2')
  .replace(/([0-9A-F]{2}H)(?=[0-9A-F]{2}H)/g, '$1 ')
  .replace(/(\w)(\.{2,}|\u2026)(?=\w)/g, '$1 $2 ')
  .split(/[\s,]+/).filter(Boolean);
/** A table row that only carries the column on down (| | |, :, ⋮): more of the same bytes. */
const isContinuation = (text) => /^[\s|:.\u22EE]+$/.test(text ?? '') && /[|:\u22EE]|\.{2,}/.test(text);
const isF0 = (tok) => tok?.kind === 'byte' && tok.value === 0xf0;
const isF7 = (tok) => tok?.kind === 'byte' && tok.value === 0xf7;

/** The run F0 … F7 in a list of tokens, or null; `open` when it has not reached F7 yet. */
function messageRun(tokens) {
  const start = tokens.findIndex(isF0);
  if (start < 0) return null;
  const run = [];
  for (let i = start; i < tokens.length; i += 1) {
    if (!tokens[i]) break;
    run.push(tokens[i]);
    if (isF7(tokens[i])) return { run, open: false };
  }
  return { run, open: true };
}

/**
 * A page set in two columns, read a column at a time: the lines of a text PDF run across the whole
 * page, so a diagram in the right column comes interleaved with the left column's lines. The gutter
 * is a strip near the middle that (almost) no cell crosses; null when there is none.
 */
export function pageColumns(page) {
  const lines = page.lines ?? [];
  const cells = lines.flatMap((l) => (l.cells ?? []).filter((c) => Number.isFinite(c.x0) && Number.isFinite(c.x1)));
  if (cells.length < 12) return null;
  const left = Math.min(...cells.map((c) => c.x0));
  const right = Math.max(...cells.map((c) => c.x1));
  const span = right - left;
  if (!(span > 0)) return null;
  // The widest strip with the fewest cells across it, split at its middle.
  let best = null;
  let run = null;
  const step = span / 200;
  for (let x = left + span * 0.3; x <= left + span * 0.7 + step; x += step) {
    const crossing = x > left + span * 0.7 ? Infinity : cells.filter((c) => c.x0 < x && c.x1 > x).length;
    const l = cells.filter((c) => c.x1 <= x).length;
    const r = cells.filter((c) => c.x0 >= x).length;
    const usable = crossing <= cells.length * 0.03 && l >= cells.length * 0.2 && r >= cells.length * 0.2;
    if (usable && run && run.crossing === crossing) { run.to = x; continue; }
    if (run && (!best || run.crossing < best.crossing || (run.crossing === best.crossing && run.to - run.from > best.to - best.from))) best = run;
    run = usable ? { from: x, to: x, crossing } : null;
  }
  if (!best) return null;
  best.x = (best.from + best.to) / 2;
  const side = (keep) => lines.map((l) => {
    const kept = (l.cells ?? []).filter((c) => keep(c));
    if (!kept.length) return null;
    // The line's box narrowed to its side, so what is found there is lit there.
    const bbox = l.bbox ? [Math.min(...kept.map((c) => c.x0)), l.bbox[1], Math.max(...kept.map((c) => c.x1)), l.bbox[3]] : l.bbox;
    return { ...l, text: kept.map((c) => c.text).join('   '), cells: kept, bbox };
  }).filter(Boolean);
  return [...side((c) => c.x0 < best.x), ...side((c) => c.x0 >= best.x)];
}

/** The box round some lines of a page, leaving out those carried over from the next page. */
function boxOf(lines) {
  const boxes = lines.filter((l) => l.bbox && l.line < 1000).map((l) => l.bbox);
  if (!boxes.length) return null;
  return [Math.min(...boxes.map((b) => b[0])), Math.min(...boxes.map((b) => b[1])), Math.max(...boxes.map((b) => b[2])), Math.max(...boxes.map((b) => b[3]))];
}

/**
 * The byte diagrams and example messages on the pages: a run from F0 to F7 written across one line
 * (or wrapped onto the next two), or down a table a byte a row (Yamaha's and Korg's way: the byte in
 * hex and binary, what it is beside it). An example is a run with every byte given; a diagram has
 * placeholders. Each keeps its page and line, and a diagram written down a table keeps each byte's
 * words, which say what it is.
 */
export function findMessages(pages, { legend = () => null } = {}) {
  const found = [];
  for (const page of pages ?? []) {
    const lines = page.lines ?? [];
    for (let i = 0; i < lines.length; i += 1) {
      const raw = tokensOf(lines[i].text);
      // A byte a picture of the page could not be read for certain is a "?" (manualScan.js): the
      // message is left out, not built with a byte missing.
      if (raw.includes('?') && raw.some((w) => isF0(readByteToken(w)))) continue;
      const tokens = raw.map(readByteToken);
      const across = messageRun(tokens);
      if (across && (across.run.length >= 5 || !across.open)) {
        // Across a line, perhaps wrapped: the rest from the next lines while they are bytes alone.
        let run = across.run;
        let open = across.open;
        let last = i;
        // A diagram set as a table (status | data bytes | status) wraps its middle cell onto the next
        // line after the closing F7 has been printed: F0H | 41H, dev, ... bbH, | F7H, then ccH, ... sum.
        for (let j = i + 1; !open && j < Math.min(lines.length, i + 3); j += 1) {
          const more = tokensOf(lines[j].text).map(readByteToken);
          if (more.length < 2 || more.some((t) => !t) || more.some((t) => isF0(t) || isF7(t))) break;
          const endCell = (lines[i].cells ?? []).at(-1)?.text?.trim();
          if (!(more.at(-1).kind === 'checksum' || (endCell && isF7(readByteToken(endCell))))) break;
          run = [...run.slice(0, -1), ...more, run.at(-1)];
          last = j;
        }
        for (let j = i + 1; open && j < Math.min(lines.length, i + 3); j += 1) {
          const more = tokensOf(lines[j].text).map(readByteToken);
          if (!more.length || more.some((t) => !t)) break;
          const end = more.findIndex(isF7);
          run = run.concat(end < 0 ? more : more.slice(0, end + 1));
          last = j;
          if (end >= 0) open = false;
        }
        const bytes = run.filter((t) => t.kind !== 'more');
        if (!open && bytes.length >= 5 && bytes.filter((t) => t.kind === 'byte').length >= 2) {
          found.push(describe({ legend: legend(page.number), page: page.number, line: lines[i].line, lastLine: lines[last].line, bbox: boxOf(lines.slice(i, last + 1)), tokens: run, labels: null, text: lines.slice(i, last + 1).map((l) => l.text).join(' ') }));
          i = last;
          continue;
        }
      }
      // Down a table: this row's first byte F0, then a byte a row until F7. Korg's tables give the
      // header in the first row (F0,42,3g,58 | EXCLUSIVE HEADER).
      const header = across?.open && across.run.length >= 2 && across.run.length < 5 && /\bF0H?\s*,/i.test(lines[i].text) ? across.run : null;
      const first = header ? { token: header[0], rest: '' } : firstByte(raw);
      if (isF0(first?.token)) {
        const run = header ? [...header] : [first.token];
        const labels = header ? header.map(() => '') : [first.rest];
        let gap = 0;
        let unread = false;
        let j = i + 1;
        for (; j < lines.length && run.length < 64; j += 1) {
          if (/^\?(?:\s|$)/.test(lines[j].text.trim())) { unread = true; continue; }
          if (isContinuation(lines[j].text)) { run.push({ kind: 'more', text: lines[j].text.trim() }); labels.push(''); gap = 0; continue; }
          const row = firstByte(tokensOf(lines[j].text));
          if (!row) { if (++gap > 2) break; continue; }
          gap = 0;
          run.push(row.token);
          labels.push(row.rest);
          if (row.more) { run.push({ kind: 'more', text: '' }); labels.push(''); }
          if (isF7(row.token)) break;
        }
        if (isF7(run.at(-1)) && run.length >= 5) {
          if (!unread) found.push(describe({ legend: legend(page.number), page: page.number, line: lines[i].line, lastLine: lines[j].line, bbox: boxOf(lines.slice(i, j + 1)), tokens: run, labels, text: lines.slice(i, j + 1).map((l) => l.text).join('\n') }));
          i = j;
        }
      }
    }
  }
  return found;
}

/**
 * A row of a byte table: the byte, and the words that say what it is. The byte may follow an index
 * column (0, 1, 7-386) and a label (EXC, DEV), and be printed twice, in binary and in hex (0iiiiiii
 * 43H); the concrete one is taken. A row indexed by a range with no value (7-386 SDATA) is a run of
 * data. Null when the row is not a byte.
 */
function firstByte(raw) {
  if (!raw.length) return null;
  // A whole message across the line is not a table row.
  // A whole message across the line is not a table row: a row gives one byte, in one or two notations.
  const read = raw.map(readByteToken);
  if (read.slice(0, 4).filter((t) => t && (t.kind === 'byte' || t.kind === 'nibble')).length > 2) return null;
  let k = 0;
  let range = false;
  const head = raw.slice(1, 4).map(readByteToken);
  const notation = (w) => /^(?:\$|0x)|[Hh]$|^[01a-z]{8}$/.test(w ?? '');
  if (/^\d+(?:\s*[-\u2013]\s*\d+)?$/.test(raw[0]) && (!readByteToken(raw[0]) || head.some((t, n) => t && notation(raw[n + 1])))) {
    range = /[-\u2013]/.test(raw[0]);
    k = 1;
  } else if (/^[a-z]\)$|^\(\d+\)$|^byte$/i.test(raw[0])) k = 1;
  const cells = raw.slice(k, k + 3).map((w, n) => ({ w, n: k + n, t: readByteToken(w) })).filter((c) => c.t && c.t.kind !== 'more');
  // Printed in binary and in hex, the hex is the one people check (and where the two disagree, as a
  // typo in one column makes them, the diagrams across a line agree with the hex).
  const concrete = cells.filter((c) => c.t.kind === 'byte' || c.t.kind === 'nibble');
  const binary = (c) => c && /^[01a-z]{8}$/.test(c.w);
  // A placeholder in binary (0vvv vvvv) followed by a bare number is the data, and the number is the
  // start of its description (16 bytes expanded to 19): a twin in hex is written as one (43H, (40)).
  const lead = cells[0];
  const placeholderFirst = lead && binary(lead) && lead.t.kind !== 'byte' && lead.t.kind !== 'nibble'
    && concrete[0]?.n === lead.n + 1 && !/^(?:\$|0x|\()|[Hh]\)?$/.test(concrete[0].w);
  const pick = (placeholderFirst ? lead : null)
    ?? (binary(concrete[0]) && concrete[1]?.n === concrete[0].n + 1 && !binary(concrete[1]) ? concrete[1] : concrete[0])
    ?? cells.find((c) => notation(c.w))
    ?? cells[0];
  if (!pick) {
    // A row whose value did not survive (a PDF that printed 0 0 Data) still says it is the data.
    if (/^data:?$/i.test(raw.filter((w) => !/^\d+$/.test(w)).join(' '))) return { token: { kind: 'placeholder', name: 'dd', text: raw.join(' ') }, rest: 'Data' };
    if (range) return { token: { kind: 'placeholder', name: 'data', text: raw[0], run: true }, rest: raw.slice(1).join(' '), more: true };
    return null;
  }
  if (pick.t.kind === 'checksum' && raw.length > pick.n + 3 && !/sum/i.test(pick.w) && !/check\s*-?\s*sum/i.test(raw.join(' '))) return null;
  // A bare pair of letters starts a row only when it doubles a letter (aa, nn); else it is a word (to, be).
  if (pick.t.bare && pick.t.name[0] !== pick.t.name[1]) return null;
  // The words around the byte, without its other notation.
  const writtenAsByte = (w) => /^(?:[01a-z]{8}|0x[0-9a-f]{2}|\$[0-9a-z]{2}|[0-9A-F]{2}H?|[0-9A-F][a-z]H?|[a-z]{2}H|([a-z])\1{6})$/i.test(w) && !/^(?:id|to|of|on|in|is|it|at|be|by|or|an|as|no)$/i.test(w);
  const twin = (n) => n <= pick.n + 1 && cells.some((c) => c.n === n && c.t.kind !== 'checksum' && writtenAsByte(c.w));
  const rest = raw.filter((w, n) => n >= k && n !== pick.n && !twin(n)).join(' ');
  return { token: pick.t, rest };
}

/**
 * What each byte of a message is. The manufacturer after F0 (one byte, or 00 and two more); a device
 * ID as a nibble (0nH, 1n, 3g) or named (dev); then the bytes the diagram gives, the last of them the
 * command and any before it the model ID; then the placeholders: the address up to where the data's
 * run starts (the byte before a "..."), the data, a size, the checksum. A byte table's own words name
 * a byte where they say what it is.
 */
export function describe(found) {
  const tokens = found.tokens.filter((t) => t.kind !== 'more');
  // A message printed with every byte given is an example; a byte table is a diagram either way (a
  // request has nothing to fill in).
  const example = !found.labels && tokens.every((t) => t.kind === 'byte');
  const roles = new Array(tokens.length).fill(null);
  roles[0] = 'start';
  roles[tokens.length - 1] = 'end';
  let i = 1;
  const manufacturer = [];
  if (tokens[1]?.kind === 'byte' && tokens[1].value === 0) {
    for (let k = 1; k <= 3 && tokens[k]?.kind === 'byte'; k += 1) { manufacturer.push(tokens[k].value); roles[k] = 'manufacturer'; }
    i = 1 + manufacturer.length;
  } else if (tokens[1]?.kind === 'byte') {
    manufacturer.push(tokens[1].value);
    roles[1] = 'manufacturer';
    i = 2;
  }
  // A byte table's words for each byte, lined up with the bytes (a continuation row has none).
  const labels = found.labels ? found.labels.filter((_, k) => found.tokens[k].kind !== 'more') : null;
  // Else a legend beside the diagram (bh: Byte Count High, cc: Check Sum) says what a named byte is.
  const label = (k) => (labels?.[k] || (tokens[k]?.name && found.legend?.get(tokens[k].name)) || '').toLowerCase();
  const DEVICE = /device|channel|dev\.?\s*(?:id|no)/;
  const isDevice = (k) => tokens[k]?.kind === 'nibble' || (tokens[k]?.kind === 'placeholder' && /^(?:dev|devid|id|n|nn)$/.test(tokens[k].name)) || DEVICE.test(label(k));
  let deviceAt = -1;
  if (isDevice(i)) {
    roles[i] = 'deviceId';
    deviceAt = i;
    i += 1;
  }
  const fixedStart = i;
  while (i < tokens.length - 1 && tokens[i].kind === 'byte') i += 1;
  // Waldorf puts the device ID after the model ID (F0 3E 13 DEV 10): the bytes before it are the
  // model, those after it end in the command.
  if (deviceAt < 0 && i > fixedStart && isDevice(i) && tokens[i + 1]?.kind === 'byte') {
    roles[i] = 'deviceId';
    deviceAt = i;
    i += 1;
    while (i < tokens.length - 1 && tokens[i].kind === 'byte') i += 1;
  }
  const fixedAt = [];
  for (let k = fixedStart; k < i; k += 1) if (k !== deviceAt) fixedAt.push(k);
  const fixed = fixedAt.map((k) => tokens[k].value);
  // In an example every byte is given, so where the fixed part ends is not shown; it is matched to a
  // diagram for that (fitChecksum).
  let command = null;
  let modelId = [];
  if (!example && fixed.length) {
    command = fixed.at(-1);
    modelId = fixed.slice(0, -1);
    for (const k of fixedAt) roles[k] = k === i - 1 ? 'command' : deviceAt > fixedStart && k > deviceAt ? 'fixed' : 'model';
    // A byte table names them itself: a device ID printed as its default (DEV $00), a byte count, the
    // command by what it does.
    for (const k of fixedAt) {
      if (DEVICE.test(label(k))) roles[k] = 'deviceId';
      else if (/model/.test(label(k))) roles[k] = 'model';
      else if (/byte\s*count|\bsize\b|length/.test(label(k))) roles[k] = 'size';
      else if (/command|function|status|request|data\s*set|parameter\s*change|dump|message\s*id|\bmsg\b|format\s*(?:no|number)/.test(label(k))) roles[k] = 'command';
    }
    // A byte after the one the table calls the command, and named nothing itself, is a fixed byte.
    const named = (k) => labels && labels[k];
    const commandAt = roles.findIndex((r, k) => r === 'command' && k >= fixedStart && k < i && named(k) && /command|function|request|dump|change|set|msg|message/.test(label(k)));
    if (commandAt >= 0) for (const k of fixedAt) if (k > commandAt && !named(k)) roles[k] = 'fixed';
    modelId = fixedAt.filter((k) => roles[k] === 'model').map((k) => tokens[k].value);
    const commands = fixedAt.filter((k) => roles[k] === 'command').map((k) => tokens[k].value);
    command = commands.length ? commands.at(-1) : null;
  }
  // The placeholders after the fixed part.
  const runIndex = found.tokens.indexOf(tokens[i]);
  const moreAt = found.tokens.findIndex((t, k) => k > runIndex && t.kind === 'more');
  const dataFrom = moreAt > 0 ? tokens.indexOf(found.tokens[moreAt - 1]) : -1;
  const checksumAt = tokens.findIndex((t) => t.kind === 'checksum' || /check\s*sum|checksum/.test(label(tokens.indexOf(t))));
  const tail = checksumAt > 0 ? checksumAt : tokens.length - 1;
  if (!example) {
    for (let k = i; k < tail; k += 1) {
      if (tokens[k].kind === 'byte') { roles[k] = 'fixed'; continue; }
      const name = tokens[k].name ?? '';
      const group = /^([a-z])[hml]$/.test(name) ? name[0] : null;
      if (tokens[k].block) roles[k] = 'data';
      else if (/model/.test(label(k))) roles[k] = 'model';
      else if (/address|offset|parameter\s*(?:group|#|no\b|number|index)|param(?:eter)?\s*(?:no|#)/.test(label(k))) roles[k] = 'address';
      else if (/size|count|length/.test(label(k))) roles[k] = 'size';
      else if (/data|value|\bbytes\b.*(?:expanded|packed|format)|packed/.test(label(k))) roles[k] = 'data';
      else if (/bank/.test(label(k))) roles[k] = 'bank';
      else if (/(?:program|patch|voice|sound|preset|performance)\s*(?:no\b|number|#)|\blocation\b/.test(label(k))) roles[k] = 'slot';
      // Parts printed high, middle and low (ahH amH alH, bhH blH): the address and the byte count.
      else if (group === 'a') roles[k] = 'address';
      else if (group === 'b' || group === 's') roles[k] = 'size';
      else if (dataFrom >= 0) roles[k] = k < dataFrom ? 'address' : 'data';
      else roles[k] = null;
    }
    if (checksumAt > 0) roles[checksumAt] = 'checksum';
    // A byte named cc (or cs, ck) after the data, just before F7, is the checksum when nothing else is.
    const lastK = tokens.length - 2;
    if (checksumAt < 0 && dataFrom >= 0 && lastK > dataFrom && /^(?:cc|cs|ck)$/.test(tokens[lastK].name ?? '')) roles[lastK] = 'checksum';
  }
  return {
    page: found.page,
    line: found.line,
    lastLine: found.lastLine,
    bbox: found.bbox ?? null,
    text: found.text,
    example,
    bytes: example ? tokens.map((t) => t.value) : null,
    tokens,
    roles,
    labels: found.labels,
    manufacturer,
    manufacturerName: MANUFACTURERS[manufacturer.map(hex2).join(' ')] ?? null,
    deviceNibble: tokens.find((t, k) => roles[k] === 'deviceId' && t.kind === 'nibble')?.high ?? null,
    modelId,
    command,
    checksumAt: roles.indexOf('checksum') > 0 ? roles.indexOf('checksum') : null,
    hasMore: moreAt > 0 || tokens.some((t) => t.block),
  };
}

/**
 * The address width the manual's diagrams agree on: the placeholders before the data's run, in each
 * diagram that shows a run. A request (RQ1) prints its address and its size as one run of
 * placeholders, so it takes its width from a message that shows a run of data.
 */
export function addressWidth(diagrams) {
  const widths = diagrams.filter((d) => !d.example && d.hasMore).map((d) => d.roles.filter((r) => r === 'address').length).filter((n) => n > 0);
  if (!widths.length) return requestWidth(diagrams);
  const counts = new Map();
  for (const w of widths) counts.set(w, (counts.get(w) ?? 0) + 1);
  return [...counts.entries()].sort((a, b) => b[1] - a[1])[0][0];
}

/**
 * With no message showing a run of data (a scan whose DT1 had a byte unread, or a page with the request
 * alone): the width from the request's own names, where they run through the alphabet in two equal
 * halves, address then size (aaH bbH ccH ssH ttH uuH), as Roland names them.
 */
function requestWidth(diagrams) {
  for (const d of diagrams) {
    if (d.example) continue;
    const names = d.tokens.filter((t, k) => d.roles[k] === null && t.kind === 'placeholder' && /^([a-z])\1$/.test(t.name ?? '')).map((t) => t.name.charCodeAt(0));
    if (names.length < 4 || names.length % 2) continue;
    const breaks = names.slice(1).map((c, k) => c - names[k] !== 1 ? k + 1 : -1).filter((k) => k >= 0);
    if (breaks.length === 1 && breaks[0] === names.length / 2) return names.length / 2;
  }
  return null;
}

/** With the width known: a diagram with no data run (a request) is the address, then its size. */
function settleRoles(diagram, width) {
  if (diagram.example || !width) return diagram;
  const roles = diagram.roles.slice();
  const open = roles.map((r, k) => (r === null && diagram.tokens[k].kind === 'placeholder' ? k : -1)).filter((k) => k >= 0);
  if (open.length && roles.every((r) => r !== 'address')) {
    open.forEach((k, n) => { roles[k] = n < width ? 'address' : (open.length - width > 1 ? 'size' : 'data'); });
  } else {
    open.forEach((k) => { roles[k] = 'data'; });
  }
  return { ...diagram, roles };
}

/** The template in the profile's words: the bytes printed, and a variable for each part named. */
export function templateOf(diagram) {
  const out = [];
  // A program number beside a bank number is the program within that bank: `$program`, as the engine
  // names it (it gives each slot its bank and its program in it); a slot alone is `$slot`.
  const slot = diagram.roles.includes('bank') ? '$program' : '$slot';
  diagram.tokens.forEach((t, k) => {
    const role = diagram.roles[k];
    const prev = out.at(-1);
    // A device ID or checksum printed as a value (DEV $00, CHK $7F) is still the part, not that value.
    if (t.kind === 'byte' && role !== 'deviceId' && role !== 'checksum' && role !== 'model') { out.push(hex2(t.value)); return; }
    const name = role === 'deviceId' ? '$deviceId' : role === 'address' ? '$address' : role === 'data' ? '$encodedValue'
      : role === 'size' ? '$size' : role === 'checksum' ? '$checksum' : role === 'slot' ? slot : role === 'bank' ? '$bank' : role === 'model' ? '$modelId'
      : `$${t.name ?? 'byte'}`;
    // A part runs over several bytes in the diagram and is one variable in the template.
    if (prev !== name || name === '$deviceId') out.push(name);
  });
  return out;
}

const KEYWORDS = [
  ['roland-7bit', /two'?s\s*comp(?:lement|\.)|2'?s\s*comp(?:lement|\.)|value\s*of\s*0\s*for\s*the\s*lower\s*7\s*bits|lower\s*7\s*bits\s*(?:are|is|become|becomes)\s*0|(?:least\s*sig\w*|lower)\s*(?:7|seven)\s*bits\s*(?:are|is|become|becomes)\s*(?:0|zero)|must\s*be\s*[0OG]{2}H?\W{0,3}7\s*bits|gives?\s*0\s*in\s*the\s*lower\s*7\s*bits|subtract(?:ed|ing)?\s+(?:it\s+)?from\s+128|128\s*minus|inverted?\s+and\s+(?:add|plus)/i],
  ['xor-7bit', /exclusive[\s-]*or|\bxor\b|\beor\b/i],
  ['sum-7bit', /lower\s*7\s*bits\s*of\s*(?:the\s*)?sum|(?:sum|data)\b[^.]{0,30}?(?:and|&)\s*(?:0x|\$)?7fh?|modulo\s*128|mod\s*128|least\s*sig\w*\s*7\s*bits(?!\s*(?:are|is|become|becomes)\s*(?:0|zero))/i],
  ['none', /no\s*check\s*sum|without\s*(?:a\s*)?check\s*sum|check\s*sum\s*(?:is\s*)?(?:not\s*used|none)/i],
];

/** Which algorithms the manual's words point at, in the order they are mentioned, with the line. */
export function checksumHints(pages) {
  const hints = [];
  for (const page of pages ?? []) {
    const lines = page.lines ?? [];
    // Only words said about the checksum: on a line that names it, or the few lines around one.
    const near = new Set();
    lines.forEach((l, i) => { if (/check\s*-?\s*sum|chksum|\bchk\b/i.test(l.text)) for (let j = i - 3; j <= i + 3; j += 1) near.add(j); });
    for (const [i, line] of lines.entries()) {
      if (!near.has(i)) continue;
      for (const [id, re] of KEYWORDS) {
        if (re.test(line.text) && !hints.some((h) => h.id === id)) hints.push({ id, page: page.number, line: line.line, text: line.text });
      }
    }
  }
  return hints;
}

/** Does an example match a diagram: the same bytes where the diagram gives them, the right length. */
function exampleFits(example, diagram) {
  const ex = example.bytes;
  const tokens = diagram.tokens;
  // A run of data printed "ddH ... eeH" may be a single byte in an example.
  const dataCount = diagram.roles.filter((r) => r === 'data').length;
  const shortest = diagram.hasMore ? tokens.length - Math.max(0, dataCount - 1) : tokens.length;
  if (!diagram.hasMore && ex.length !== tokens.length) return null;
  if (ex.length < shortest) return null;
  // Lined up from the front up to the data, and from the back after it.
  const dataStart = diagram.roles.indexOf('data');
  const front = dataStart >= 0 ? dataStart : tokens.length;
  for (let k = 0; k < front; k += 1) {
    if (tokens[k].kind === 'byte' && tokens[k].value !== ex[k]) return null;
    if (tokens[k].kind === 'nibble' && (ex[k] & 0xf0) !== tokens[k].high) return null;
  }
  const back = tokens.length - 1 - (diagram.roles.lastIndexOf('data') >= 0 ? diagram.roles.lastIndexOf('data') : front - 1);
  for (let k = 0; k < back; k += 1) {
    const t = tokens[tokens.length - 1 - k];
    if (t.kind === 'byte' && t.value !== ex[ex.length - 1 - k]) return null;
  }
  // Where the diagram's parts fall in the example's bytes.
  const shift = ex.length - tokens.length;
  const at = (role, first = true) => {
    const k = first ? diagram.roles.indexOf(role) : diagram.roles.lastIndexOf(role);
    if (k < 0) return -1;
    return k > (diagram.roles.indexOf('data') >= 0 ? diagram.roles.indexOf('data') : k) ? k + shift : k;
  };
  // Where the sum may start: at the address, the size or the data (Roland's runs from the address,
  // a Yamaha dump's from the data after its byte count); the example decides which.
  const byStart = new Map();
  for (const role of ['address', 'size', 'slot', 'bank', 'data']) {
    const k = at(role);
    if (k >= 0 && (!byStart.has(k) || role !== 'data')) byStart.set(k, role);
  }
  const starts = [...byStart.keys()].sort((a, b) => a - b);
  return {
    checksum: diagram.checksumAt != null ? diagram.checksumAt + shift : null,
    from: starts[0] ?? null,
    starts,
    startRoles: starts.map((k) => byStart.get(k)),
    to: (diagram.checksumAt != null ? diagram.checksumAt + shift : ex.length - 1) - 1,
  };
}

/**
 * The worked examples of a scan whose every byte was read right, which their own checksums show: those one
 * algorithm holds for, where it does for two of them, or for one and is the algorithm the manual's words
 * give. One digit misread in an example (08 for 03) breaks its sum, and says nothing about the algorithm.
 */
function readRight(examples, hints) {
  const ADDRESS = 5;
  const fits = (a) => examples.filter((e) => computeChecksum(a.id, e.bytes.slice(ADDRESS, -2)) === e.bytes.at(-2));
  const best = CHECKSUM_ALGORITHMS.filter((a) => a.width === 1).map((a) => ({ held: fits(a), hinted: hints.some((h) => h.id === a.id) }))
    .sort((a, b) => b.held.length - a.held.length || Number(b.hinted) - Number(a.hinted))[0];
  return best && (best.held.length >= 2 || (best.held.length === 1 && best.hinted)) ? best.held : [];
}

/**
 * The checksum, decided by the printed examples. Each example is lined up with a diagram it fits;
 * every algorithm is tried over the diagram's range (the address to the end of the data). One that
 * gives the printed checksum on every example is the answer. With no diagram to line an example up
 * with, the byte before F7 is taken as the checksum and every range ending before it is tried, which
 * proves less, and says so. With no example at all, the manual's words give a guess, marked as one.
 */
export function fitChecksum(diagrams, examples, hints = []) {
  const trials = [];
  for (const example of examples) {
    const diagram = diagrams.find((d) => d.checksumAt != null && exampleFits(example, d));
    const place = diagram ? exampleFits(example, diagram) : null;
    trials.push({ example, diagram, place });
  }
  const proven = trials.filter((t) => t.place && t.place.from != null && t.place.checksum != null);
  if (proven.length) {
    // The earliest start that some algorithm holds for on every example.
    let holding = [];
    let fromRole = null;
    for (const [n, start] of proven[0].place.starts.entries()) {
      fromRole = proven[0].place.startRoles[n];
      const from = (place) => place.starts[proven[0].place.starts.indexOf(start)] ?? place.from;
      holding = CHECKSUM_ALGORITHMS.filter((a) => a.width === 1).filter((a) => proven.every(({ example, place }) =>
        computeChecksum(a.id, example.bytes.slice(from(place), place.to + 1)) === example.bytes[place.checksum]));
      if (holding.length) {
        for (const t of proven) t.place.from = from(t.place);
        break;
      }
    }
    if (holding.length) {
      const best = holding.find((a) => hints.some((h) => h.id === a.id)) ?? holding[0];
      return {
        id: best.id,
        type: PROFILE_CHECKSUM[best.id] ?? null,
        label: best.label,
        proof: 'example',
        fromRole,
        alsoFits: holding.filter((a) => a !== best).map((a) => a.id),
        examples: proven.map(({ example, place }) => ({ page: example.page, line: example.line, text: example.text, from: place.from, to: place.to, at: place.checksum })),
      };
    }
    return { id: null, type: null, proof: 'none-fits', examples: proven.map(({ example }) => ({ page: example.page, line: example.line, text: example.text })) };
  }
  // No diagram lines an example up: the byte before F7, over whichever ranges hold for every example.
  const loose = examples.filter((e) => e.bytes.length >= 6);
  if (loose.length) {
    const fits = [];
    for (const a of CHECKSUM_ALGORITHMS.filter((x) => x.width === 1)) {
      for (let from = 1; from < loose[0].bytes.length - 2; from += 1) {
        if (loose.every((e) => from < e.bytes.length - 2 && computeChecksum(a.id, e.bytes.slice(from, -2)) === e.bytes.at(-2))) fits.push({ id: a.id, from });
      }
    }
    if (fits.length) {
      const best = fits.find((f) => hints.some((h) => h.id === f.id)) ?? fits[0];
      const algorithm = CHECKSUM_ALGORITHMS.find((a) => a.id === best.id);
      return { id: best.id, type: PROFILE_CHECKSUM[best.id] ?? null, label: algorithm.label, proof: loose.length > 1 ? 'examples-without-diagram' : 'one-example-without-diagram', from: best.from, alsoFits: [...new Set(fits.filter((f) => f.id !== best.id).map((f) => f.id))], examples: loose.map((e) => ({ page: e.page, line: e.line, text: e.text })) };
    }
  }
  // No diagram has a checksum byte: the manual's messages carry none.
  if (diagrams.length && diagrams.every((d) => d.checksumAt == null) && !hints.some((h) => h.id !== 'none')) {
    return { id: null, type: 'none', label: 'No checksum', proof: 'diagrams', examples: [] };
  }
  const hinted = hints.find((h) => h.id !== 'none') ?? hints[0];
  if (hinted) {
    const algorithm = CHECKSUM_ALGORITHMS.find((a) => a.id === hinted.id);
    return { id: hinted.id, type: hinted.id === 'none' ? 'none' : PROFILE_CHECKSUM[hinted.id] ?? null, label: algorithm?.label ?? 'No checksum', proof: 'words', hint: hinted, examples: [] };
  }
  return null;
}

const COMMAND_LINE = /\b(?:data\s*set|data\s*request|request\s*data|parameter\s*change|parameter\s*request|bulk\s*dump|dump\s*request|data\s*dump|write\s*request|\b(?:DT|RQ)\d\b)/i;

/** A table of commands (DT1 12H Data Set 1): the byte and what the manual calls it. */
export function readCommands(pages) {
  const commands = new Map();
  for (const page of pages ?? []) {
    for (const line of page.lines ?? []) {
      // One command a line: a line naming several (a list of a diagram's bytes) or an example is not one.
      if (!COMMAND_LINE.test(line.text) || /F0H?\b/.test(line.text) || /example/i.test(line.text)) continue;
      if ((line.text.match(/\b[0-7][0-9A-F]\s*H\b/g) ?? []).length > 1) continue;
      const byte = line.text.match(/\b([0-7][0-9A-F])\s*H\b/) ?? line.text.match(/\b0x([0-7][0-9A-F])\b/i);
      if (!byte) continue;
      const value = parseInt(byte[1], 16);
      if (commands.has(value)) continue;
      // The name without the table's ruling and the byte in its other notations.
      // A bullet the PDF gives as a letter (a ❍ in a symbol font reads "m") is not part of the name.
      const name = tokensOf(line.text.replace(byte[0], ' ')).filter((w) => !readByteToken(w) || /^[A-Za-z]{3,}$/.test(w)).join(' ').replace(/[()]/g, ' ').replace(/\s+/g, ' ').trim()
        .replace(/^[a-z]\s+(?=[A-Z])/, '');
      commands.set(value, { value, name, page: page.number, line: line.line });
    }
  }
  return commands;
}

/** "Model ID: 14H", "Model ID 00H 00H 00H 0EH": the bytes, when the manual states them in words. */
export function readModelId(pages) {
  for (const page of pages ?? []) {
    for (const line of page.lines ?? []) {
      // The bytes with their H, so a model's own name (D-50) is not taken for one.
      const m = line.text.match(/model\s*(?:id|number)\b.{0,40}?((?:\b[0-7][0-9A-F]H\b[\s,]*){1,4})/i);
      if (m) return { bytes: m[1].trim().split(/[\s,]+/).map((b) => parseInt(b.replace(/h$/i, ''), 16)), page: page.number, line: line.line, text: line.text };
    }
  }
  // Yamaha's data lists write it without the H, after an equals sign: "Model ID = 7F 17".
  for (const page of pages ?? []) {
    for (const line of page.lines ?? []) {
      const m = line.text.match(/model\s*id\s*=\s*((?:[0-7][0-9A-F](?:\s+|$)){1,4})/i);
      if (m) return { bytes: m[1].trim().split(/\s+/).map((b) => parseInt(b, 16)), page: page.number, line: line.line, text: line.text };
    }
  }
  return null;
}

/**
 * Everything the manual says about its message format, as candidates: the diagrams (each a template),
 * the address width, the model ID, the commands by name, the printed examples, and the checksum with
 * its proof. Nothing here is confirmed: a message built from it, answered by the synth, does that.
 */
/** What a diagram's own table calls its command byte ("DATA FORMAT ERROR 26H"), without the byte. */
function commandLabel(d) {
  const k = d.roles.indexOf('command');
  const label = k >= 0 ? d.labels?.[k] : null;
  if (!label) return null;
  const words = tokensOf(label).filter((w) => !readByteToken(w) || /^[A-Za-z]{3,}$/.test(w)).join(' ').replace(/[()]/g, ' ').replace(/\s+/g, ' ').trim();
  return /[A-Za-z]{3,}/.test(words) && !/^(?:command|function)(?:\s*id)?$/i.test(words) ? words : null;
}

/** With the model ID known from a byte table: those bytes of a diagram are the model, any after them the command. */
function splitModel(diagram, model) {
  if (diagram.labels) return diagram;
  const fixed = diagram.roles.map((r, k) => (r === 'model' || r === 'command' ? k : -1)).filter((k) => k >= 0);
  const values = fixed.map((k) => diagram.tokens[k].value);
  if (values.length < model.length || model.some((b, n) => values[n] !== b)) return diagram;
  const roles = diagram.roles.slice();
  fixed.forEach((k, n) => { roles[k] = n < model.length ? 'model' : 'command'; });
  const rest = values.slice(model.length);
  return { ...diagram, roles, modelId: model, command: rest.length ? rest.at(-1) : null };
}

/** A legend beside the diagrams, `bh: Byte Count High`: what each named byte is, by page. */
export function readLegends(pages) {
  const byPage = new Map();
  for (const page of pages ?? []) {
    const legend = new Map();
    for (const line of page.lines ?? []) {
      const m = String(line.text).match(/^\s*([a-z]{1,3})\s*:\s+([A-Za-z].{2,60})$/);
      if (m && !legend.has(m[1])) legend.set(m[1], m[2].trim());
    }
    byPage.set(page.number, legend);
  }
  // A diagram reads the legend on its own page and the pages either side.
  return (number) => {
    const merged = new Map();
    for (const n of [number, number - 1, number + 1]) for (const [k, v] of byPage.get(n) ?? []) if (!merged.has(k)) merged.set(k, v);
    return merged;
  };
}

export function readMessageFormat(pages) {
  const legend = readLegends(pages);
  // Each page read whole and, if it is set in two columns, a column at a time; whichever finds more.
  // A byte table may run on over the page break: each page is read with the start of the next one
  // after it, and keeps only the messages that start on it.
  const list = pages ?? [];
  // A scan's byte tables in binary are read by their words (byteTables.js). Where a manual has them, what
  // the byte-by-byte reading makes of a scanned page stands only if it has the same model ID.
  const worded = byteTables(list);
  const tabled = worded.messages.map((m) => ({ ...describe(m), commandName: m.commandName }));
  const model = tabled[0]?.modelId.join();
  const scannedPages = new Set(list.filter((p) => p.scanned).map((p) => p.number));
  const messages = [...tabled, ...list.flatMap((page, n) => {
    const read = (lines) => {
      const next = list[n + 1];
      const carry = next ? (pageColumns(next) ?? next.lines ?? []).slice(0, 20).map((l) => ({ ...l, line: (lines.at(-1)?.line ?? 0) + 1000 + l.line })) : [];
      return findMessages([{ ...page, lines: [...lines, ...carry] }], { legend }).filter((m) => m.line < 1000 + (lines.at(-1)?.line ?? 0));
    };
    const whole = read(page.lines ?? []);
    const columns = pageColumns(page);
    if (!columns) return whole;
    const split = read(columns);
    // The reading that finds more, and on a tie, more of each message (a diagram cut short by the
    // other column's lines is shorter).
    const weight = (found) => found.length * 1000 + found.reduce((n, m) => n + m.tokens.length, 0);
    return weight(split) > weight(whole) ? split : whole;
  }).filter((m) => !scannedPages.has(m.page) || (!worded.taken.has(`${m.page}:${m.line}`) && (!tabled.length || m.example || m.modelId.join() === model)))];
  const firstPass = messages.filter((m) => !m.example);
  const width = addressWidth(firstPass);
  const diagrams = firstPass.map((d) => settleRoles(d, width));
  const hints = checksumHints(pages);
  const examples = [...readRight(worded.examples, hints), ...messages.filter((m) => m.example && m.bytes.length >= 6)];
  const commands = readCommands(pages);
  const stated = readModelId(pages);
  const vendor = diagrams.find((d) => d.manufacturer.length && d.manufacturer[0] < 0x7e) ?? null;
  const ownRaw = vendor ? diagrams.filter((d) => d.manufacturer.join() === vendor.manufacturer.join()) : diagrams;
  // The model ID: what a byte table names so, else what the diagrams print most often. A diagram
  // across a line cannot tell a model byte from a command byte (F0H 43H 1nH 7FH 17H is all model
  // ID; F0H 41H dev 00H 00H 41H 12H ends in a command), so it takes the split from that.
  const tally = (list) => {
    const counts = new Map();
    for (const m of list) counts.set(m.join(' '), (counts.get(m.join(' ')) ?? 0) + 1);
    return [...counts.entries()].sort((a, b) => b[1] - a[1])[0]?.[0]?.split(' ').filter(Boolean).map(Number) ?? null;
  };
  const named = tally(ownRaw.filter((d) => d.labels && d.modelId.length).map((d) => d.modelId));
  const own = named ? ownRaw.map((d) => splitModel(d, named)) : ownRaw;
  const modelFromDiagrams = named ?? tally(own.filter((d) => d.modelId.length).map((d) => d.modelId));
  const checksum = fitChecksum(own, examples.filter((e) => !vendor || e.bytes.slice(1, 1 + vendor.manufacturer.length).join() === vendor.manufacturer.join()), hints);
  // A message drawn across a line and again as a byte table is one shape.
  // Messages for another model of the maker's (a GS or XG message in a synth's manual) are kept
  // apart: they are not this device's format.
  const main = (modelFromDiagrams ?? []).join(' ');
  const isOther = (d) => d.modelId.length > 0 && main && d.modelId.join(' ') !== main;
  const seen = new Set();
  // A message drawn across a line and then set out as a byte table: the table names its bytes, so
  // it stands for both.
  const sameMessage = (a, b) => a.command === b.command && a.modelId.join() === b.modelId.join() && (a.deviceNibble ?? -1) === (b.deviceNibble ?? -1) && Math.abs(a.page - b.page) <= 1;
  const tableFor = (d) => own.find((t) => t.labels && sameMessage(d, t) && (t.page > d.page || t.line >= d.line));
  // Where the two disagree (Waldorf's format line prints a checksum its table leaves out), the shape
  // says so: which one the synth follows is for it to show.
  const differs = new Map();
  for (const d of own) {
    const t = !d.labels && tableFor(d);
    // Named differently (BB NN beside Location) is the same message; a byte or a checksum more is not.
    const sign = (x) => `${templateOf(x).filter((w) => !w.startsWith('$')).join(' ')}|${x.roles.includes('checksum')}`;
    if (t && sign(t) !== sign(d) && !differs.has(t)) differs.set(t, { page: d.page, line: d.line, text: d.text, template: templateOf(d) });
  }
  const unique = own.filter((d) => !isOther(d)).filter((d) => d.labels || !tableFor(d)).filter((d) => {
    const key = `${d.deviceNibble ?? ''}|${templateOf(d).join(' ')}`;
    if (seen.has(key)) return false;
    seen.add(key);
    return true;
  });
  const shapes = unique.map((d) => ({
    page: d.page,
    line: d.line,
    text: d.text,
    lastLine: d.lastLine,
    bbox: d.bbox,
    command: d.command,
    commandName: d.commandName ?? (d.command != null ? commands.get(d.command)?.name ?? commandLabel(d) : null),
    template: templateOf(d),
    roles: d.roles,
    // A message that carries no data asks for it: an address and a size (RQ1), an address alone, a
    // bank and program, or a command the manual calls a request.
    request: !d.roles.includes('data') && (d.roles.some((r) => r === 'address' || r === 'size' || r === 'slot' || r === 'bank')
      || /request|rq\d/i.test(`${commands.get(d.command)?.name ?? ''} ${(d.labels ?? []).join(' ')}`)),
    deviceHigh: d.deviceNibble,
    ...(differs.has(d) ? { differs: differs.get(d) } : {}),
  }));
  nameShapes(shapes);
  const format = {
    manufacturer: vendor ? { bytes: vendor.manufacturer, name: vendor.manufacturerName } : null,
    deviceId: vendor?.deviceNibble != null ? { nibble: vendor.deviceNibble } : null,
    modelId: stated ?? (modelFromDiagrams ? { bytes: modelFromDiagrams, from: 'diagram' } : null),
    addressBytes: width,
    shapes,
    otherModels: own.filter(isOther).map((d) => ({ page: d.page, line: d.line, text: d.text, modelId: d.modelId })),
    commands: [...commands.values()],
    examples: examples.map((e) => ({ page: e.page, line: e.line, text: e.text, bytes: e.bytes })),
    checksum,
    hints,
  };
  // The dumps among the shapes, with where each value sits and how the data is packed (manualDump.js).
  format.packing = readPacking(pages);
  format.dumps = readDumps(pages, format, { packing: format.packing });
  format.blocks = readBlockTable(pages);
  return format;
}

/**
 * The blocks a bulk dump sends, from a table that lists each with its byte count and top address
 * (Yamaha's "Bulk Dump Block": "Common   80   50   36   00   00", the count in decimal and hex, then
 * the address). A run of numbered blocks is printed as its first, a row of colons and its last with
 * only the byte that counts them ("Part 16   0F"): the address's middle byte, as Yamaha numbers
 * parts, elements and keys ("37 pp 00"). A block of no bytes (a bulk header or footer) is left out.
 * `[{ name, group, base, size, stride, instances, page, line }]`.
 */
export function readBlockTable(pages) {
  const blocks = [];
  for (const page of pages ?? []) {
    let inTable = false;
    let quiet = 0;
    let open = null;
    let group = '';
    let section = '';
    for (const line of page.lines ?? []) {
      const text = line.text.replace(/[|]/g, ' ').trim();
      if (/byte\s*count/i.test(text) && /top\s*address/i.test(text)) { inTable = true; quiet = 0; group = ''; section = ''; continue; }
      if (!inTable) continue;
      const cells = text.split(/\s{2,}/).map((c) => c.trim()).filter(Boolean);
      const row = cells.length >= 6 && cells.slice(-5).every((c, i) => (i === 0 ? /^\d+$/.test(c) : i === 1 ? /^[0-9A-F]{2}$/i.test(c) : /^(?:[0-9A-F]{2}|[a-z]{2})$/.test(c)));
      if (row) {
        const [dec, hex, ...address] = cells.slice(-5);
        quiet = 0;
        open = null;
        if (Number(dec) !== parseInt(hex, 16)) continue;
        const words = cells.slice(0, -5);
        if (words.length > 1 && /^[A-Z][A-Z0-9 ()+/-]*$/.test(words[0])) group = words.shift();
        // A section's bulk header (no bytes) names the section its blocks are in: MULTI, VOICE (NORMAL).
        if (!Number(dec) || address.some((b) => /^[a-z]{2}$/.test(b))) { if (group) section = group; continue; }
        const title = (t) => t.toLowerCase().replace(/(^|[\s(])([a-z])/g, (_, a, b) => a + b.toUpperCase());
        const name = section ? `${title(section)} ${words.join(' ')}` : words.join(' ');
        const block = { name, group: section || group, base: address.map((b) => b.toUpperCase()).join(' '), size: Number(dec), instances: 1, page: page.number, line: line.line };
        blocks.push(block);
        open = block;
        continue;
      }
      if (/^[:\s]+$/.test(text) && open) continue;
      // The run's last: its name and the counting byte alone.
      const last = open && cells.length >= 2 && /^[0-9A-F]{2}$/i.test(cells.at(-1)) ? parseInt(cells.at(-1), 16) : null;
      if (last != null) {
        const mid = open.base.split(' ');
        const first = parseInt(mid[mid.length - 2], 16);
        if (last > first) {
          open.instances = last - first + 1;
          open.stride = mid.map((_, i) => (i === mid.length - 2 ? '01' : '00')).join(' ');
          open.name = open.name.replace(/\s*\S+$/, '').trim() || open.name;
          open.last = cells.slice(0, -1).join(' ');
        }
        open = null;
        continue;
      }
      if (cells.length && !/^[A-Z][A-Z0-9 ()+/-]*$/.test(cells[0]) && (quiet += 1) > 3) inTable = false;
    }
  }
  return blocks;
}

/**
 * An id for each shape, as a profile names its message shapes: the manual's own short name for the
 * command where it gives one (DT1, RQ1), else what the message does (dump, change, request), and the
 * device byte's kind where that is what tells them apart (Yamaha's 0n, 1n, 3n).
 */
function nameShapes(shapes) {
  const taken = new Set();
  for (const s of shapes) {
    const words = `${s.commandName ?? ''}`;
    // A short code in capitals among ordinary words (DT1, SNDR): the manual's own name for it.
    const caps = /[a-z]/.test(words) ? words.match(/\b[A-Z]{2,4}\d?\b/g) : null;
    // Roland's own, also where a picture of the page ran the heading's words together ("RequestData1RQ1").
    const code = words.match(/(?:^|[^A-Za-z])((?:DT|RQ)\d)(?!\d)/i)?.[1] ?? caps?.at(-1);
    const named = words.replace(/[^A-Za-z ]+/g, ' ').trim().split(/\s+/).filter((w) => w.length > 1 && !/^(?:command|id|the|of|data)$/i.test(w)).slice(0, 4).join('-').toLowerCase();
    const does = s.request ? 'request' : s.roles.includes('data') && s.roles.includes('size') ? 'dump' : s.roles.includes('data') ? (s.roles.includes('address') ? 'change' : 'dump') : 'message';
    let base = code ? code.toLowerCase() : named || does;
    if (!code && !named && s.deviceHigh != null && s.deviceHigh !== 0) base = `${does}-${(s.deviceHigh >> 4).toString(16)}n`;
    let id = base;
    for (let n = 2; taken.has(id); n += 1) id = `${base}-${n}`;
    taken.add(id);
    s.id = id;
  }
}

const ROLE_VARIABLE = { address: '$address', size: '$size', slot: '$slot', bank: '$bank', data: '$encodedValue' };
const hexBytes = (bytes) => bytes.map(hex2).join(' ');

/**
 * The checksum a shape carries, in the profile's terms: its type, and the range it covers from one
 * of the template's parts to another. The range starts where the printed examples proved it does,
 * else at the first part after the header (as Roland's, from the address; Yamaha's, from the byte
 * count). Null when the shape has no checksum byte or the type is not one a profile can hold.
 */
export function shapeChecksum(shape, checksum) {
  const at = shape.template.indexOf('$checksum');
  if (at < 0 || !checksum?.type || checksum.type === 'none') return null;
  const parts = shape.template.slice(0, at).filter((t) => Object.values(ROLE_VARIABLE).includes(t) || t === '$program');
  if (!parts.length) return null;
  const wanted = checksum.fromRole === 'slot' && parts.includes('$program') ? '$program' : checksum.fromRole && ROLE_VARIABLE[checksum.fromRole];
  const from = wanted && parts.includes(wanted) ? wanted : parts[0];
  return { type: checksum.type, from, to: parts.at(-1) };
}

/**
 * The device byte a profile keeps as its default, and what each shape's device byte becomes. Where
 * the manual gives the device ID as a channel in the low nibble (1nH, 3g), the high nibble is part of
 * the message: the default is that of the message that changes a parameter (Yamaha's 1n), and a
 * shape whose high nibble differs prints it with the first channel (20 for 2n), as the profiles do.
 */
export function deviceBytes(format) {
  const shapes = format?.shapes ?? [];
  const nibbled = shapes.filter((s) => s.deviceHigh != null && s.template.includes('$deviceId'));
  if (!nibbled.length) return { deviceId: null, literal: new Map() };
  const change = nibbled.find((s) => !s.request && !s.template.includes('$size')) ?? nibbled[0];
  const literal = new Map();
  for (const s of nibbled) if (s.deviceHigh !== change.deviceHigh) literal.set(s, hex2(s.deviceHigh));
  return { deviceId: hex2(change.deviceHigh), literal };
}

/** A template as bytes and names, the model ID written out, so 00 00 41 and $modelId compare equal. */
const spelled = (template, model) => (template ?? []).flatMap((t) => (t === '$modelId' && model ? model.split(/\s+/) : String(t).split(/\s+/))).map((t) => t.toUpperCase());
const sameTemplate = (a, b, model) => {
  const x = spelled(a, model);
  const y = spelled(b, model);
  return x.length === y.length && x.every((t, i) => t === y[i]);
};

/**
 * What adding the chosen parts of a manual's format to a profile would do, without doing it: for
 * each shape, `add`, or `same` (the profile already has it, often from its family template), or
 * `clash` (the profile has a shape by that id that is built differently); and for the IDs, whether
 * each is new, the same, or different from what the profile has.
 */
export function formatPlan(merged, format) {
  const have = merged?.messageShapes ?? [];
  const { literal } = deviceBytes(format);
  const model = format?.modelId?.bytes?.length ? hexBytes(format.modelId.bytes) : merged?.modelId ?? null;
  const shapes = (format?.shapes ?? []).map((s) => {
    const template = s.template.map((t) => (t === '$deviceId' && literal.has(s) ? literal.get(s) : t));
    const same = have.find((h) => sameTemplate(h.template ?? [], template, model));
    const clash = !same && have.find((h) => h.id === s.id);
    return { shape: s, template, status: same ? 'same' : clash ? 'clash' : 'add', with: same?.id ?? clash?.id ?? null };
  });
  const compare = (mine, theirs) => (mine == null ? null : theirs == null || theirs === '' ? 'add' : theirs.toUpperCase() === mine.toUpperCase() ? 'same' : 'differs');
  const manufacturerId = format?.manufacturer ? hexBytes(format.manufacturer.bytes) : null;
  const modelId = format?.modelId?.bytes?.length ? hexBytes(format.modelId.bytes) : null;
  const { deviceId } = deviceBytes(format);
  // Each dump the shapes carry: added with its shape, unless the profile has one framed the same, or
  // it is a bank of programs (its layout is the program's, repeated; not one a profile lays out).
  const haveDumps = merged?.dumps ?? [];
  const dumps = (format?.dumps ?? []).map((d) => {
    const same = haveDumps.find((h) => h.message?.matcher?.prefix && sameTemplate(h.message.matcher.prefix, d.prefix, model));
    return { dump: d, status: d.kind === 'bank' ? 'bank' : d.payload.size == null ? 'unsized' : same ? 'same' : 'add', with: same?.id ?? null };
  });
  return {
    shapes,
    dumps,
    ids: {
      manufacturerId: { value: manufacturerId, status: compare(manufacturerId, merged?.manufacturerId), has: merged?.manufacturerId ?? null },
      modelId: { value: modelId, status: compare(modelId, merged?.modelId), has: merged?.modelId ?? null },
      deviceId: { value: deviceId, status: compare(deviceId, merged?.deviceId), has: merged?.deviceId ?? null },
    },
  };
}

/**
 * The chosen shapes and IDs added to a model, as a copy: each shape marked imported and unverified,
 * citing its page and line, and its checksum's range in the profile's terms; an ID set only where
 * the profile (with its family) has none, never changed. `chosen`: the shape ids to add, and `ids`
 * to set the IDs. The document is the one the model already cites for this file, or appended.
 * Parameters read from the manual's address map are then linked to the change message (linkToFormat).
 * `{ ok, model, added, same, kept, linked, errors }`.
 */
export function formatToModel(model, merged, format, { chosen = [], ids = true, source = {}, packOrder = undefined } = {}) {
  const next = JSON.parse(JSON.stringify(model ?? {}));
  const plan = formatPlan(merged ?? next, format);
  plan.packing = format?.packing ?? null;
  next.sources ??= [];
  let doc = next.sources.findIndex((d) => (source.sha256 && d.sha256 === source.sha256) || (!source.sha256 && source.file && d.file === source.file));
  const pages = [...new Set(plan.shapes.filter((p) => chosen.includes(p.shape.id)).map((p) => p.shape.page))].sort((a, b) => a - b);
  const note = `Message format read by the manual importer from page${pages.length === 1 ? '' : 's'} ${pages.join(', ')}: the shapes and IDs it gives are unverified until the device answers a message built from them.`;
  if (doc < 0) {
    next.sources.push({
      type: 'manual',
      ...(source.title ? { title: source.title } : {}),
      ...(source.file ? { file: source.file } : {}),
      ...(source.sha256 ? { sha256: source.sha256 } : {}),
      notes: note,
    });
    doc = next.sources.length - 1;
  } else {
    next.sources[doc] = { ...next.sources[doc], notes: `${next.sources[doc].notes ? `${next.sources[doc].notes} ` : ''}${note}` };
  }
  let kept = 0;
  if (ids) {
    for (const [field, entry] of Object.entries(plan.ids)) {
      if (entry.status === 'add') next[field] = entry.value;
      else if (entry.status === 'differs') kept += 1;
    }
  }
  next.messageShapes ??= [];
  const taken = new Set([...(merged?.messageShapes ?? []), ...next.messageShapes].map((s) => s.id));
  let added = 0;
  let same = 0;
  const shapeIds = new Map();
  for (const p of plan.shapes) {
    if (!chosen.includes(p.shape.id)) continue;
    if (p.status === 'same') { same += 1; shapeIds.set(p.shape.id, p.with); continue; }
    let id = p.status === 'clash' ? `${p.shape.id}-manual` : p.shape.id;
    for (let n = 2; taken.has(id); n += 1) id = `${p.status === 'clash' ? `${p.shape.id}-manual` : p.shape.id}-${n}`;
    taken.add(id);
    const checksum = shapeChecksum(p.shape, format.checksum);
    shapeIds.set(p.shape.id, id);
    next.messageShapes.push({
      id,
      kind: 'sysex',
      template: p.template,
      ...(checksum ? { checksum } : {}),
      source: { doc, page: p.shape.page, line: p.shape.line },
      provenance: {
        source: 'imported', verifiedRoundTrip: false, verifiedFullDump: false, verifiedOnHardware: null,
        confirmations: 0, contributors: [], importedFrom: 'manual',
      },
    });
    added += 1;
  }
  const dumps = addDumps(next, plan, { chosen, ids: shapeIds, doc, packOrder });
  // The parameters already read from the manual's address map, sent through its change message now
  // that the profile has one.
  const shapes = { messageShapes: [...next.messageShapes, ...(merged?.messageShapes ?? [])] };
  const linked = linkToFormat(next, shapes);
  // And each block of the address map framed as the dump it arrives in, asked for by its request.
  const blocks = blockDumps(next, { ...shapes, dumps: merged?.dumps ?? [], modelId: next.modelId ?? merged?.modelId }, { declared: format?.blocks ?? [] });
  return { model: next, added, same, kept, linked, dumps: dumps + blocks.framed, blocks: blocks.framed, blockNotes: blocks.notes, ...validate(next) };
}

/**
 * What formatToModel would frame of the address map's blocks and the bulk dump table's (blockDumps),
 * for the screen to show before anything is added: one entry a block, its instances together.
 * `{ blocks: [{ name, address, size, instances, laid, frameOnly, request }], notes }`.
 */
export function planBlockDumps(model, merged, format, chosen = []) {
  const plan = formatPlan(merged ?? model, format);
  const next = { scopes: JSON.parse(JSON.stringify(model?.scopes ?? {})), dumps: [], requests: [], modelId: model?.modelId ?? merged?.modelId ?? plan.ids.modelId.value };
  const shapes = plan.shapes.filter((p) => chosen.includes(p.shape.id)).map((p) => {
    const checksum = shapeChecksum(p.shape, format.checksum);
    return { id: p.with ?? p.shape.id, kind: 'sysex', template: p.template, ...(checksum ? { checksum } : {}) };
  });
  const { notes } = blockDumps(next, { messageShapes: [...shapes, ...(merged?.messageShapes ?? [])], dumps: merged?.dumps ?? model?.dumps ?? [], modelId: next.modelId }, { declared: format?.blocks ?? [] });
  const groups = new Map();
  for (const d of next.dumps ?? []) {
    const key = d.manualBlock.replace(/#\d+$/, '');
    const request = (next.requests ?? []).find((r) => r.id === d.request);
    const g = groups.get(key);
    if (g) { g.instances += 1; continue; }
    groups.set(key, {
      key, name: d.name.replace(/ 1$/, ''), address: request?.address ?? null, size: d.message.payload.size,
      instances: 1, laid: d.layout.length, frameOnly: !!d.frameOnly, request: request ? request.shape : null,
    });
  }
  return { blocks: [...groups.values()], notes };
}

/**
 * The dumps of the chosen shapes, framed as the manual draws them, in place on `model`: the bytes that
 * name each, where its data starts and how much there is, packed or not (`packOrder`: the order the
 * user chose, else the manual's; `null` for none), its checksum, and the request that asks for it.
 * A dump the parameters of its table were already laid out in (manualImport.js's layDumps) is
 * framed; a second dump of the same table gets a copy of that layout. The number framed.
 */
export function addDumps(model, plan, { chosen = [], ids = new Map(), doc = 0, packOrder = undefined } = {}) {
  let framed = 0;
  model.dumps ??= [];
  for (const { dump: d, status } of plan.dumps ?? []) {
    if (status !== 'add' || !chosen.includes(d.shape)) continue;
    const order = packOrder === undefined ? (d.packed ? (plan.packing?.order ?? 'msb-low-first') : null) : packOrder;
    const wire = d.payload.size == null ? null : order ? packedSize(d.payload.size) : d.payload.size;
    const checksum = d.checksum && wire != null ? { ...d.checksum, toOffset: d.payload.offset + wire - 1, byteOffset: d.payload.offset + wire } : null;
    const message = {
      matcher: { prefix: d.prefix, suffix: ['F7'] },
      payload: { offset: d.payload.offset, size: d.payload.size, ...(order ? { pack: { type: 'packed8to7', packOrder: order, groupSize: 7 } } : {}) },
      ...(checksum ? { checksum } : {}),
      completion: { messages: 1, ...(wire != null ? { bytes: d.payload.offset + wire + (checksum ? 1 : 0) + 1 } : {}) },
    };
    const key = d.table ? `${d.table.page}:${d.table.line}` : null;
    const waiting = key ? model.dumps.find((x) => x.manualTable === key && !x.message) : null;
    const framedLike = key ? model.dumps.find((x) => x.manualTable === key && x.message) : null;
    const taken = new Set(model.dumps.map((x) => x.id));
    let id = d.id;
    for (let n = 2; taken.has(id) && waiting?.id !== id; n += 1) id = `${d.id}-${n}`;
    const fields = {
      name: d.name, kind: d.kind, message,
      ...(d.request && ids.get(d.request) ? { requestShape: ids.get(d.request) } : {}),
      source: { doc, page: d.page, line: d.line },
      provenance: { source: 'imported', verifiedRoundTrip: false, verifiedFullDump: false, verifiedOnHardware: null, confirmations: 0, contributors: [], importedFrom: 'manual' },
    };
    const dump = waiting ?? { id, ...(key ? { manualTable: key } : {}), layout: framedLike ? JSON.parse(JSON.stringify(framedLike.layout ?? [])) : [] };
    Object.assign(dump, waiting ? { id: taken.has(id) && waiting.id !== id ? waiting.id : id } : {}, fields);
    if (!waiting) model.dumps.push(dump);
    trimLayout(dump);
    framed += 1;
  }
  if (!model.dumps.length) delete model.dumps;
  return framed;
}

/** The bytes `n` eight-bit bytes take packed seven at a time with their top bits in an eighth. */
function packedSize(n) {
  return Math.floor(n / 7) * 8 + (n % 7 ? (n % 7) + 1 : 0);
}
