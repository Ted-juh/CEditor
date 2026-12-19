// offsetTables.js: the parameter tables of Roland's first SysEx synths (D-50, D-550 and their kin), where
// a parameter's place is a plain count from the start of its block:
//
//     *4-4 Each partial block consists of the following.
//     Offset   Function                     Value
//       0      WG   Pitch   Coarse          0 - 72   (C1,C#1 - C7)
//       1      WG   Pitch   Fine            0 - 100  (-50 - +50)
//
// and where each block starts is in tables of its own, which name the table that lays the block out:
//
//     Address               Description
//     [ 00 - 00 - 00 ]      Upper Partial-1   temp.area    *4-1, 4-4
//     [ 00 - 00 - 40 ]      Upper Partial-2   temp.area    *4-1, 4-4
//
// Most of these manuals exist only as scans, so each thing read is checked against what else the page
// says of it. The offsets count up by one, so one that could not be read is known from those round it,
// and one that breaks the count was misread. The value a synth shows spans as many steps as the one sent.
// A block's start is printed twice, in the address map and in the list of the patch's parts. What none of
// that settles is left out of the row, and the row says so.

import { add7 } from '../generated/dpd/codecs.mjs';

const norm = (s) => String(s ?? '').replace(/[\u2010-\u2015\u2212]/g, '-').replace(/\u00a0/g, ' ').replace(/\s+/g, ' ').trim();
const hex = (bytes) => bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
const valueOf = (bytes) => bytes.reduce((n, b) => n * 128 + b, 0);
const bytesOf = (v, width) => Array.from({ length: width }, (_, i) => Math.floor(v / 128 ** (width - 1 - i)) % 128);

/** "Offset  Function  Value", "Address  Description": a table's header, however its later words read. */
const HEADER = /^(?:\S{1,2}\s+)?(offset|address)\W?\s+(?:\w{1,5}tion|descri\S*|parameter|name)\b/i;
/** "*4-4 Each partial block consists of the following." The star is often read as something else. */
const SECTION = /^\S{0,2}?\s?(\d)\s?[-~=]\s?(\d{1,2})\s+each\s+([a-z]+)\s+(?:block|memory)/i;
/** The dash of a range, as a picture gives it. */
const DASH = '(?:[-~=_.\u00ab\u00bb*]{1,4})';
/**
 * A value's range, after the name: "0 - 72", "\u00a2 =~ 100", "oc - 100", "0 - i6d". Its ends as read: one that is
 * not digits was not read.
 */
const VALUE = new RegExp(`(?:^|\\s)['.\\u2018]?\\s?([0-9]{1,3}|0?[OoCcGge\\u00a2\\u00a9][CcNn]?|\\?)\\s*${DASH}\\s*([0-9]{1,3}(?=\\s|$|[({])|\\?|[0-9A-Za-z]{1,3}(?=\\s*(?:[({]|$)))`);
/** One byte of a block's start, as a picture gives it. */
const START = new RegExp(`^\\W{0,2}([0-9a-zA-Z?]{1,4})\\s*${DASH}\\s*([0-9A-Za-z?]{1,3})\\s*${DASH}\\s*([0-9A-Za-z?]{1,3})\\s*[\\])}1]{0,2}\\s+([A-Za-z].*)$`);
const HEX_ALIKE = { O: '0', o: '0', Q: '0', D: '0', I: '1', l: '1' };

/** Where the block table says a block is laid out: "*4-1, 4-4" is 4-4, and 4-1 a note. */
const REFS = /[^\sA-Za-z0-9]?[A-Za-z]{0,2}\d?\s?[-~=]\s?[\d$\u00a7]{1,2}(?:\s*,?\s*\S{0,3}\d\s?[-~=]\s?[\d$\u00a7]{1,2})*\s*$/;
const TEMPORARY = /\s+\(?\S{0,2}mp[.,]?\s*ar\S{0,3}(?=\s|$).*$/i;

const textOf = (line) => norm((line.cells ?? []).length ? line.cells.map((c) => c.text).join(' ') : line.text);

/** A name as a manual gives it: the words of its cells, a stroke at either end left off. */
const nameOf = (text) => norm(text)
  // A last mark that may be a 1 ("Level |") is a number to settle (settleNames), not a speck.
  .replace(/\s[|!\][Il]$/, ' ?').replace(/^[^A-Za-z0-9(]+|[^A-Za-z0-9)#?+]+$/g, '').replace(/\s[-~=.,:;]+(?=\s|$)/g, '');

/** "0x3F"-like bytes out of "00", "OC", "\u00a30": null when it is not two hex digits for certain. */
function startByte(raw) {
  const s = [...raw.slice(-2)].map((c) => HEX_ALIKE[c] ?? c).join('');
  if (raw.length !== 2 || !/^[0-9A-F]{2}$/.test(s)) return null;
  const b = parseInt(s, 16);
  return b <= 0x7f ? b : null;
}

/**
 * The pages' lines in the order a reader takes them, each with its page. A page set in two columns
 * already has its left column's lines before its right one's (linesFromRuns, manualScan.js).
 */
function* allLines(pages) {
  for (const page of pages ?? []) {
    if (page.imageOnly && !page.scanned) continue;
    for (const line of page.lines ?? []) yield { page, line, text: textOf(line) };
  }
}

/** A parameter row: its offset (null where unread), its name and what follows it; or null. */
function parameterRow(text) {
  // A speck or a scanner's edge before the offset: ": 4 Patch Name 5".
  const t = text.replace(/^(?:[^0-9A-Za-z?]{1,2}|[a-z?])\s+(?=(?:\d{1,2}|\?)\s+[A-Za-z])/, '');
  const m = /^(\d{1,3}|\?|\S{1,3})\s+([A-Za-z(].*)$/.exec(t);
  if (!m) return null;
  const read = m[1];
  const offset = /^\d{1,3}$/.test(read) ? Number(read) : null;
  const value = VALUE.exec(m[2]);
  if (!value) return null;
  const name = nameOf(m[2].slice(0, value.index));
  // A name has a word in it: "1 - 100" under a wrapped value does not.
  if (!/[A-Za-z]{3,}/.test(name) || name.length > 60) return null;
  return { read, offset, name, min: value[1], max: value[2], rest: norm(m[2].slice(value.index + value[0].length)) };
}

/** A row with a name and no value that could be read ("18 TVF ENV Depth EE"). Only inside a table. */
function rowWithoutValue(text) {
  const m = /^(\d{1,3}|\?)\s+([A-Z][A-Za-z].*)$/.exec(text);
  if (!m || /[.;]$/.test(m[2])) return null;
  const words = m[2].split(' ');
  if (words.length > 8 || !/[A-Za-z]{3,}/.test(m[2])) return null;
  return { read: m[1], offset: /^\d/.test(m[1]) ? Number(m[1]) : null, name: nameOf(words.filter((w) => /[A-Za-z0-9]/.test(w)).join(' ')), min: '?', max: '?', rest: '' };
}

/** The tables and the block starts on the pages, as printed; nothing checked yet. */
function scan(pages) {
  const tables = [];
  const starts = [];
  let section = null;
  let table = null;
  let list = null;
  let idle = 0;
  for (const { page, line, text } of allLines(pages)) {
    if (!text) continue;
    const at = { page: page.number, line: line.line, key: `p${page.number}l${line.line}`, scanned: !!page.scanned };
    const s = SECTION.exec(text);
    if (s) {
      section = { ref: `${s[1]}-${s[2]}`, title: s[3].toLowerCase(), ...at };
      table = null;
      list = null;
      continue;
    }
    const h = HEADER.exec(text);
    if (h) {
      list = { absolute: h[1].toLowerCase() === 'address', section, entries: [], keys: [at.key] };
      starts.push(list);
      table = h[1].toLowerCase() === 'offset' ? { section, rows: [], keys: [at.key] } : null;
      if (table) tables.push(table);
      idle = 0;
      continue;
    }
    if (list) {
      const m = START.exec(text);
      if (m) {
        const bytes = [m[1], m[2], m[3]].map(startByte);
        const refs = REFS.exec(m[4])?.[0] ?? '';
        const name = norm(m[4].replace(REFS, '').replace(TEMPORARY, '')).replace(/[*%\s]+$/, '').replace(/\s?[-~=]+\s?(?=\d+$)/, ' ');
        list.entries.push({ bytes: bytes.includes(null) ? null : bytes, read: norm(text).slice(0, 18), name, refs: [...refs.matchAll(/\d\s?[-~=]\s?[\d$\u00a7]/g)].map((r) => r[0].replace(/\s?[-~=]\s?/, '-').replace(/[$\u00a7]/, '5')), ...at });
        list.keys.push(at.key);
        idle = 0;
        continue;
      }
    }
    if (table) {
      const row = parameterRow(text) ?? (table.rows.length ? rowWithoutValue(text) : null);
      if (row) {
        list = null;
        table.rows.push({ ...row, ...at, bbox: line.bbox ?? null, text });
        table.keys.push(at.key);
        idle = 0;
        continue;
      }
      // A value carried over onto the next line: "OFF,ON,KEY)". Kept with its row, to be checked there.
      const last = table.rows.at(-1);
      if (last && idle === 0 && last.page === at.page && /[),]/.test(text) && text.length < 40 && !/^\S{0,2}\d\s?[-~=]\s?\d/.test(text)) {
        last.rest = norm(`${last.rest} ${text}`);
        table.keys.push(at.key);
        continue;
      }
    }
    idle += 1;
    if (idle > 3) { table = null; list = null; }
  }
  return { tables: tables.filter((t) => t.rows.length >= 4), starts: starts.filter((l) => l.entries.length) };
}

/**
 * The offsets of a table, from its count: rows run down the page by one, so the offset less the row's
 * place is the same all the way down, and grows by one for each row the reading missed. The readings
 * that fit that, as many as can, stand; one alone between two that disagree with it does not. A row
 * between two that stand, with the same difference, has the offset its place gives it.
 */
export function countOffsets(read) {
  const step = read.map((v, i) => (v == null ? null : v - i));
  const length = read.map(() => 0);
  const from = read.map(() => -1);
  read.forEach((v, i) => {
    if (v == null || step[i] < 0) return;
    length[i] = 1;
    for (let j = 0; j < i; j += 1) {
      if (length[j] && step[j] <= step[i] && length[j] + 1 + (step[j] === step[i] ? 0.5 : 0) > length[i]) {
        length[i] = length[j] + 1 + (step[j] === step[i] ? 0.5 : 0);
        from[i] = j;
      }
    }
  });
  const out = read.map(() => null);
  const best = length.indexOf(Math.max(0, ...length));
  if (best < 0 || !length[best]) return out;
  const kept = [];
  for (let i = best; i >= 0; i = from[i]) kept.unshift(i);
  const times = new Map();
  for (const i of kept) times.set(step[i], (times.get(step[i]) ?? 0) + 1);
  const sure = kept.filter((i) => times.get(step[i]) >= 2);
  for (const i of sure) out[i] = read[i];
  // A table starts at 0: the rows above the first reading that fits it.
  if (sure.length && step[sure[0]] === 0) for (let i = 0; i < sure[0]; i += 1) out[i] = i;
  sure.forEach((i, k) => {
    const next = sure[k + 1];
    if (next != null && step[next] === step[i]) for (let j = i + 1; j < next; j += 1) out[j] = j + step[i];
  });
  return out;
}

/** The labels in "(OFF,ON,KEY)", where there are as many as the value has steps; else null. */
function labelsFor(text, steps) {
  const inner = /^[({]\s*(.*?)\s*[)}]?$/.exec(text)?.[1];
  if (!inner || steps < 2 || steps > 32) return null;
  const parts = inner.split(/\s*[,.]\s*/).map(norm);
  if (parts.length !== steps || parts.some((p) => !p || p.length > 20 || !/[A-Za-z0-9+-]/.test(p))) return null;
  return parts;
}

/** The value shown, "(-50 - +50)" or "(1 - 100)": its two ends, or null. */
function shownIn(text) {
  const m = new RegExp(`^[({]\\s*([-+=~]?\\d{1,3})\\s*${DASH}\\s*([-+=~]?\\d{1,3})\\s*(?:[)}]|$)`).exec(text);
  if (!m) return null;
  // A minus is read as any short stroke; the second end's sign is a plus or nothing.
  const min = Number(m[1].replace(/^[=~]/, '-'));
  const max = Number(m[2].replace(/^[=~]/, ''));
  return max > min ? { min, max } : null;
}

/** A row's value, checked against the value it shows: `{ range, shown, options, description, notes }`. */
function settleValue(row, startsAtZero) {
  const notes = [];
  const shown = shownIn(row.rest);
  const span = shown ? shown.max - shown.min : null;
  let min = /^\d+$/.test(row.min) ? Number(row.min) : null;
  let max = /^\d+$/.test(row.max) ? Number(row.max) : null;
  if (min == null && startsAtZero) {
    min = 0;
    notes.push(`The value's first number was read \u201c${row.min}\u201d: 0, as in the rest of the table.`);
  }
  // A SysEx data byte holds no more than 127.
  if (max != null && (max > 127 || (min != null && max <= min))) {
    notes.push(`The value's last number was read \u201c${row.max}\u201d, which it cannot be: left out.`);
    max = null;
  }
  if (span != null && min != null) {
    if (max == null) {
      max = min + span;
      if (max <= 127) notes.push(`The value's last number could not be read; ${max}, from the ${shown.min} to ${shown.max} shown beside it.`);
      else max = null;
    } else if (max - min !== span) {
      notes.push(`The value reads ${min} to ${max}, and the ${shown.min} to ${shown.max} shown beside it has ${span + 1} steps, not ${max - min + 1}: left out. Type it in from the page.`);
      max = null;
    }
  }
  if (max == null && min != null && span == null && /^\([^()]*\)$/.test(row.rest)) {
    const count = row.rest.split(',').length;
    if (count >= 2 && labelsFor(row.rest, count)) {
      max = min + count - 1;
      notes.push(`The value's last number could not be read; ${max}, from the ${count} values named beside it.`);
    }
  }
  const range = min != null && max != null ? { min, max } : null;
  if (!range && !notes.some((n) => /left out/.test(n))) notes.push('The value\u2019s range could not be read for certain: left out. Type it in from the page.');
  const labels = range && !shown ? labelsFor(row.rest, range.max - range.min + 1) : null;
  return {
    range, notes, confirmed: !!shown || !!labels,
    shown: range && shown && (shown.min !== range.min || shown.max !== range.max) ? shown : null,
    options: labels ? labels.map((label, i) => ({ wire: range.min + i, label })) : null,
    description: !shown && !labels && /[A-Za-z0-9]{2}/.test(row.rest) ? row.rest.replace(/^[({]\s*|\s*[)}]$/g, '') : '',
  };
}

/** "Time ?", where the row above is Time 1 and the one below Time 3 (or something else): Time 2. */
function settleNames(rows) {
  const parts = rows.map((r) => /^(.*\D)\s(\d{1,2}|\?|[^\w\s]|[A-Za-z])$/.exec(r.name));
  rows.forEach((row, i) => {
    const m = parts[i];
    if (!m || /^\d+$/.test(m[2]) || (/^[A-Z]$/i.test(m[2]) && !/[Il]/.test(m[2]))) return;
    const same = (k) => (parts[k] && parts[k][1].toLowerCase() === m[1].toLowerCase() && /^\d+$/.test(parts[k][2]) ? Number(parts[k][2]) : null);
    const above = i > 0 ? same(i - 1) : null;
    const below = i + 1 < rows.length ? same(i + 1) : null;
    const n = above != null && (below == null || below === above + 2) ? above + 1 : above == null && below != null && below >= 1 ? below - 1 : null;
    if (n == null) return;
    row.nameNote = `Its number was read \u201c${m[2]}\u201d; ${n}, from the rows beside it.`;
    row.name = `${m[1]} ${n}`;
  });
}

/** A number lost whole: "Level 0", "Level", "Level 2". */
function lostNumbers(rows) {
  rows.forEach((row, i) => {
    const near = [rows[i - 1], rows[i + 1]].map((r) => /^(.*\D)\s(\d{1,2})$/.exec(r?.name ?? ''));
    if (near.every((m) => m && m[1].toLowerCase() === row.name.toLowerCase()) && Number(near[1][2]) === Number(near[0][2]) + 2) {
      row.name = `${row.name} ${Number(near[0][2]) + 1}`;
      row.nameNote = `Its number could not be read; ${Number(near[0][2]) + 1}, from the rows above and below it.`;
    }
  });
}

/** The entries of a list of starts that run upward, as they must; the rest have none. */
function settleStarts(list) {
  const values = list.entries.map((e) => (e.bytes ? valueOf(e.bytes) : null));
  const length = values.map(() => 0);
  const from = values.map(() => -1);
  values.forEach((v, i) => {
    if (v == null) return;
    length[i] = 1;
    for (let j = 0; j < i; j += 1) if (length[j] && values[j] < v && length[j] + 1 > length[i]) { length[i] = length[j] + 1; from[i] = j; }
  });
  const kept = new Set();
  const best = length.indexOf(Math.max(0, ...length));
  if (best >= 0 && length[best]) for (let i = best; i >= 0; i = from[i]) kept.add(i);
  return list.entries.map((e, i) => ({ ...e, value: kept.has(i) ? values[i] : null }));
}

/** How many letters apart two words are. */
function apart(a, b) {
  let row = Array.from({ length: b.length + 1 }, (_, j) => j);
  for (let i = 1; i <= a.length; i += 1) {
    const next = [i];
    for (let j = 1; j <= b.length; j += 1) next[j] = Math.min(row[j] + 1, next[j - 1] + 1, row[j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
    row = next;
  }
  return row[b.length];
}

/** A block's name in the words the tables' own titles use: "Upper Partiai ]" is Upper Partial 1. */
const blockName = (name, titles) => norm(name.replace(/(?:\s?[-~=]+\s?|\s)[\]|!Il]$/, ' 1').split(' ').map((word) => {
  const title = titles.find((t) => word.length >= 4 && apart(word.toLowerCase(), t) <= (t.length > 5 ? 2 : 1));
  return title ? title[0].toUpperCase() + title.slice(1) : word;
}).join(' '));

/** A range that could not be read, where the others of its run ("Time 1" to "Time 5") all have the same. */
function fromTheirRun(rows, values) {
  const run = rows.map((r) => /^(.*\D)\s\d{1,2}$/.exec(r.name)?.[1].toLowerCase() ?? null);
  rows.forEach((row, i) => {
    if (values[i].range || !run[i]) return;
    const others = values.filter((v, k) => k !== i && run[k] === run[i] && v.range && !v.fromRun).map((v) => v.range);
    if (others.length < 2 || others.some((o) => o.min !== others[0].min || o.max !== others[0].max)) return;
    const { min, max } = others[0];
    values[i] = { ...values[i], range: { min, max }, fromRun: true, notes: [`The value's range could not be read; ${min} to ${max}, as the ${others.length} others of its run have.`] };
  });
}

const keyOf = (name) => name.toLowerCase().replace(/[^a-z0-9]/g, '');

/**
 * Where each block a table lays out is on the device: `[{ name, base }]`, `base` null where the manual's
 * addresses for it could not be read. Read from the address map, and from the list of the patch's parts,
 * which counts from the patch's start: the two say the same thing, so each checks and completes the other.
 */
function placesOf(starts, titles) {
  const absolute = new Map();
  const relative = new Map();
  for (const list of starts) {
    for (const entry of settleStarts(list)) {
      const e = { ...entry, name: blockName(entry.name, titles) };
      if (/memory|reverb/i.test(e.name) || !/[a-z]{3}/i.test(e.name)) continue;
      const into = list.absolute ? absolute : relative;
      const key = keyOf(e.name);
      // The first list that gives it: the temporary area, the one an editor writes to, comes first.
      if (!into.has(key)) into.set(key, e);
    }
  }
  // How far the parts' list counts from: the same for every part both give.
  const shifts = new Map();
  for (const [key, e] of absolute) {
    const r = relative.get(key);
    if (e.value != null && r?.value != null) shifts.set(e.value - r.value, (shifts.get(e.value - r.value) ?? 0) + 1);
  }
  const [shift, times] = [...shifts.entries()].sort((a, b) => b[1] - a[1])[0] ?? [null, 0];
  const out = [];
  for (const key of new Set([...absolute.keys(), ...relative.keys()])) {
    const a = absolute.get(key);
    const r = relative.get(key);
    const other = r?.value != null && times >= 2 ? r.value + shift : null;
    const own = a?.value ?? null;
    const value = own != null && other != null && own !== other ? null : own ?? other;
    const base = value == null ? null : hex(bytesOf(value, 3));
    // One block under two readings of its name.
    if (base && out.some((p) => p.base === base)) continue;
    out.push({ name: (a ?? r).name, refs: [...(a?.refs ?? []), ...(r?.refs ?? [])], base, page: (a ?? r).page });
  }
  return out;
}

/** "Extension (for future)", and a picture's spellings of it. */
const RESERVED = /^ex(?!p)\w{4,7}n\b(?:\s*\(.*)?$/i;

/**
 * The rows of the manual's offset tables, as the importer's candidates, and the lines they and the
 * block lists took (`claimed`, the importer's line keys). A row of a block that comes several times
 * (a patch's four partials) carries every place it has (`places`): one row to check, a parameter each.
 */
export function offsetCandidates(pages) {
  const { tables, starts } = scan(pages);
  const rows = [];
  const claimed = new Set();
  if (!tables.length) return { rows, claimed, tables: [] };
  for (const list of starts) for (const key of list.keys) claimed.add(key);
  const places = placesOf(starts, ['upper', 'lower', ...tables.map((t) => t.section?.title).filter(Boolean)]);
  const names = [];
  for (const table of tables) {
    for (const key of table.keys) claimed.add(key);
    const title = table.section?.title ?? '';
    const named = title ? places.filter((p) => new RegExp(`(?:^|\\s)${title}(?:\\s\\d+)?$`, 'i').test(p.name)) : [];
    const at = named.length ? named : places.filter((p) => table.section && p.refs.includes(table.section.ref));
    const label = title ? title[0].toUpperCase() + title.slice(1) : 'Offset table';
    names.push(label);
    settleNames(table.rows);
    lostNumbers(table.rows);
    const offsets = countOffsets(table.rows.map((r) => r.offset));
    const mins = table.rows.filter((r) => /^\d+$/.test(r.min));
    const startsAtZero = mins.length >= 8 && mins.filter((r) => Number(r.min) === 0).length >= mins.length * 0.95;
    const last = Math.max(-1, ...offsets.filter((o) => o != null));
    // As long as its last row says, or, where that one was not read, as far as the next block's start.
    const begins = places.filter((p) => p.base).map((p) => valueOf(p.base.split(' ').map((x) => parseInt(x, 16)))).sort((p, q) => p - q);
    const gaps = at.filter((p) => p.base).map((p) => { const v = valueOf(p.base.split(' ').map((x) => parseInt(x, 16))); return (begins.find((x) => x > v) ?? Infinity) - v; });
    const gap = Math.min(...gaps, Infinity);
    const size = gap > last && gap <= last + 4 ? gap : offsets.at(-1) != null ? last + 1 : null;
    let before = -1;
    const called = new Map();
    const values = table.rows.map((row) => settleValue(row, startsAtZero));
    fromTheirRun(table.rows, values);
    const times = (v) => values.filter((x) => x.range?.max === v.range.max).length;
    table.rows.forEach((row, i) => {
      const offset = offsets[i];
      const value = values[i];
      const notes = [];
      if (offset == null) {
        notes.push(`Its offset could not be read for certain (\u201c${row.read}\u201d), and the rows around it do not settle it: left out. Type it in from the page.`);
      } else {
        if (row.offset !== offset) notes.push(`The offset was read \u201c${row.read}\u201d; ${offset}, from the count of the rows around it.`);
        if (before >= 0 && offset - before > 1 && offsets[i - 1] != null) {
          notes.push(offset - before === 2 ? `The page has a row between this one and the one above (offset ${before + 1}) that could not be read: add it by hand.`
            : `The page has rows between this one and the one above (offsets ${before + 1} to ${offset - 1}) that could not be read: add them by hand.`);
        }
        before = offset;
      }
      const bytes = offset == null ? null : bytesOf(offset, 2);
      const known = at.filter((p) => p.base);
      if (bytes) {
        notes.push(known.length
          ? `Offset ${offset} in the ${title || 'block'}. On the device: ${known.map((p) => `${hex(add7(p.base.split(' ').map((b) => parseInt(b, 16)), bytes))} (${p.name})`).join(', ')}. A candidate until a dump from the device confirms it.`
          : `Offset ${offset} in the ${title || 'block'}, whose start on the device could not be read.`);
      }
      // Read twice the same and still wrong (80 for 50): what neither the count nor a shown value can see.
      const alone = row.scanned && value.range && !value.confirmed && times(value) === 1;
      const reserved = RESERVED.test(row.name);
      if (reserved) notes.push('Kept free by the synth for later, not a parameter: left out.');
      if (row.nameNote) notes.push(row.nameNote);
      // A name printed twice in one block ("Low EQ Frequency", for the high one too): two parameters.
      const same = called.get(keyOf(row.name));
      if (same != null && !reserved) {
        notes.push(`The page prints \u201c${row.name}\u201d at offset ${same} as well: told apart by a number here.`);
        row.name = `${row.name} (2)`;
      } else if (offset != null) called.set(keyOf(row.name), offset);
      rows.push({
        key: row.key, page: row.page, line: row.line, kind: 'name',
        name: row.name, group: label, cc: null, range: value.range, options: value.options,
        ...(value.shown ? { shown: value.shown } : {}),
        description: value.description, table: label, text: row.text, bbox: row.bbox,
        notes: [...notes, ...value.notes, ...(alone ? [`No other row goes up to ${value.range.max}, and nothing beside it confirms it: check it against the page.`] : [])],
        accepted: !reserved && !/\?/.test(row.name) && offset != null && !!value.range && !alone,
        offsetRow: true,
        ...(bytes ? { address: { bytes, read: row.read, mended: [], scanned: row.scanned } } : {}),
        ...(bytes ? {
          places: (known.length ? known : [{ name: label, base: null }]).map((p) => ({
            name: p.name, base: p.base, stride: null, instances: 1, note: '', ...(size ? { size } : {}),
          })),
        } : {}),
      });
      const made = rows.at(-1);
      if (made.places) [made.block] = made.places;
    });
  }
  return { rows, claimed, tables: names };
}
