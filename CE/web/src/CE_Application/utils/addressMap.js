// Where each block of an address map starts, read from the manual's own tables of blocks.
//
// A Roland map (and the maps set the same way) prints each block's parameters in a table of their
// own, under the block's name, with addresses counted from the block's start:
//
//     * Patch Tone
//     |   00 00 | 0aaa aaaa | OSC Wave   (0 - 6) |
//
// Where that block starts is printed once, higher up, in tables of blocks rather than parameters: a
// top one of start addresses, and under a block's name one of offsets within it.
//
//     |  10 00 00 00 | Temporary Patch       |        * Patch
//     |  20 00 00 00 | User Patch (A-1)      |        |   00 01 00 | Patch Tone 1   |
//                                                     |   00 02 00 | Patch Tone 2   |
//
// So "Patch Tone" starts at 10 00 00 00 + 00 01 00, there are three of them 00 01 00 apart, and its
// OSC Wave is at 10 00 01 00 on the device: what the device profile's scope says as base, stride and
// instances. The chain is followed by name, as a reader of the manual follows it:
//
//   - A block's name is matched to a table entry exactly, or with a number after it ("Patch Tone 1",
//     "Studio Set Part (Part 1)"): numbered entries are the block's instances, their spacing its
//     stride. A run shortened with ":" counts to the last number printed.
//   - A table of blocks under a heading is offsets within that heading's block, whose own start is
//     found the same way; one under no heading gives start addresses.
//   - Where the manual names a block twice over (a Temporary Patch and 64 User Patches), the
//     Temporary one is the one an editor writes to.
//
// What the chain cannot reach (a heading spelled differently from its entry, a block numbered both
// in itself and in its parent) is said, and its parameters keep the address the table prints,
// counted from a start the profile does not know: they are read in, and not sent anywhere.

import { add7 } from '../generated/dpd/codecs.mjs';

const norm = (s) => String(s ?? '').replace(/[\u2010-\u2015\u2212]/g, '-').replace(/\u00a0/g, ' ').replace(/\s+/g, ' ').trim();
const hex = (bytes) => bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
const value = (bytes) => bytes.reduce((n, b) => n * 128 + b, 0);
const bytesOf = (v, width) => {
  const out = new Array(width).fill(0);
  for (let i = width - 1; i >= 0; i -= 1) { out[i] = v % 128; v = Math.floor(v / 128); }
  return out;
};

/** A table row: an address, then what is at it. "#" marks a value over several bytes. */
const ROW = /^\|?\s*#?\s*((?:[0-9A-Fa-f]{2}\s+){1,3}[0-9A-Fa-f]{2})\s*[hH]?\s*\|\s*(.*?)\s*\|?\s*$/;
const BITS = /\b[01][01a-z]{3}\s[01a-z]{4}\b/;
const SIZE = /^total\s*size$/i;
/** A line holding only the next byte of a value over several: "|   | 0000 bbbb |   |". */
const CONTINUED = /^\|?\s*\|\s*([01a-z]{4}\s[01a-z]{4})\s*\|/;
/** Four bits a byte: Roland's nibbled values. */
const NIBBLE = /^0000\s[01a-z]{4}$/;
/** "|   :   |   |": a run of numbered rows shortened. */
const ELIDED = /^\|?\s*:\s*\|/;
/** "* Patch Tone": a block's name over its table. Short, no sentence in it. */
const HEADING = /^\s*[*\u25a0\u25cf\u274d]+\s*([A-Za-z][A-Za-z0-9 &/()#+'-]{0,60}?)\s*$/;
/** Where a map starts afresh: its title, or the line naming the model it is for. */
const MAP_START = /address\s*map|model\s*id\s*=/i;

/**
 * A page's lines, a column at a time where the page is set in two columns of address tables (Roland's
 * later manuals), with each line's `column` (0 or 1). A page whose split falls inside one table (the
 * gap before a range column) is left whole: both sides must hold address rows of their own.
 */
export function addressColumns(page) {
  const lines = page?.lines ?? [];
  const split = splitColumns(lines);
  if (!split) return lines;
  const [left, rest] = split;
  const rows = (side) => side.filter((l) => ROW.test(norm(l.text))).length;
  // A split through a table leaves its rows cut: "(0 - 3) |" on the right, "|   00 00 | Name" open
  // on the left. Where many are, the gap was inside one table, not between two columns.
  const cut = (side) => {
    const ruled = side.filter((l) => norm(l.text).includes('|'));
    const open = ruled.filter((l) => {
      const t = norm(l.text);
      return !/^[|+*]/.test(t) || !/[|+]$/.test(t);
    });
    return ruled.length ? open.length / ruled.length : 0;
  };
  if (rows(left) + rows(rest) < 3 || cut(left) > 0.2 || cut(rest) > 0.2) return lines;
  return [...left.map((l) => ({ ...l, column: 0 })), ...rest.map((l) => ({ ...l, column: 1 }))];
}

/**
 * The page's lines either side of a gutter: an upright strip near the middle that no cell crosses,
 * with lines on both sides of it. Counted in lines, not cells: a column of ruled tables has many
 * more cells than one of prose beside it. Null where there is none.
 */
function splitColumns(lines) {
  const cells = lines.flatMap((l) => (l.cells ?? []).filter((c) => Number.isFinite(c.x0) && Number.isFinite(c.x1)));
  if (cells.length < 12) return null;
  const left = Math.min(...cells.map((c) => c.x0));
  const span = Math.max(...cells.map((c) => c.x1)) - left;
  if (!(span > 0)) return null;
  const step = span / 200;
  let best = null;
  let run = null;
  const close = () => { if (run && (!best || run.to - run.from > best.to - best.from)) best = run; run = null; };
  for (let x = left + span * 0.3; x <= left + span * 0.7; x += step) {
    const crossing = cells.filter((c) => c.x0 < x && c.x1 > x).length;
    const l = lines.filter((line) => (line.cells ?? []).some((c) => c.x1 <= x)).length;
    const r = lines.filter((line) => (line.cells ?? []).some((c) => c.x0 >= x)).length;
    const usable = crossing <= cells.length * 0.01 && l >= lines.length * 0.15 && r >= lines.length * 0.15;
    if (!usable) { close(); continue; }
    if (run) run.to = x; else run = { from: x, to: x };
  }
  close();
  if (!best || best.to - best.from < step * 3) return null;
  const at = (best.from + best.to) / 2;
  const side = (keep) => lines.map((l) => {
    const kept = (l.cells ?? []).filter(keep);
    if (!kept.length) return null;
    const bbox = l.bbox ? [Math.min(...kept.map((c) => c.x0)), l.bbox[1], Math.max(...kept.map((c) => c.x1)), l.bbox[3]] : l.bbox;
    return { ...l, text: kept.map((c) => c.text).join('   '), cells: kept, bbox };
  }).filter(Boolean);
  return [side((c) => c.x0 < at), side((c) => c.x0 >= at)];
}

/** The key a line is known by, the importer's own: its page and line, and its column where split. */
export const lineKey = (page, line) => `p${page}l${line.line}${line.column ? `c${line.column}` : ''}`;

const clean = (s) => norm(s).replace(/<\*>/g, '').replace(/\s+/g, ' ').trim().toLowerCase();

/** Two spellings of one name: the same, or a long one a letter or so apart ("Systh" for "Synth"). */
function sameName(a, b) {
  if (a === b) return true;
  const n = Math.min(a.length, b.length);
  if (n < 10 || Math.abs(a.length - b.length) > 1) return false;
  const allowed = Math.floor(n / 10);
  let row = Array.from({ length: b.length + 1 }, (_, j) => j);
  for (let i = 1; i <= a.length; i += 1) {
    const next = [i];
    for (let j = 1; j <= b.length; j += 1) {
      next[j] = Math.min(row[j] + 1, next[j - 1] + 1, row[j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
    }
    row = next;
  }
  return row[b.length] <= allowed;
}

/** An entry's name split into the block it names and its number: "Patch Tone 1", "Part (Part 1)". */
function entryParts(entry) {
  let e = clean(entry);
  let temporary = false;
  if (e.startsWith('temporary ')) { e = e.slice(10); temporary = true; }
  const m = /^(.*?)\s+(?:(\d+)|\(\s*[^()\d]*?\s*#?\s*(\d+)\s*\))$/.exec(e);
  return m ? { base: m[1], n: Number(m[2] ?? m[3]), whole: e, temporary } : { base: e, n: null, whole: e, temporary };
}

/** An entry's name against a block's: `{ n, temporary }` (n its number, or null) when it names it. */
function matchEntry(entry, block) {
  const b = clean(block);
  const parts = entryParts(entry);
  if (b.startsWith('temporary ') && clean(entry) === b) return { n: null, temporary: false };
  if (sameName(parts.whole, b)) return { n: null, temporary: parts.temporary };
  if (parts.n != null && sameName(parts.base, b)) return { n: parts.n, temporary: parts.temporary };
  return null;
}

/**
 * The address map on some pages (each line with `text`, `line`, and `column` where split):
 * `{ blocks: Map name -> block, blockOf: Map lineKey -> name, blockRows: Set lineKey, multi, named }`:
 * `named` is `multi` again, keyed by `nameKey`; `multi`
 * the values marked "#" as printed over several bytes: lineKey -> `{ bytes, nibbles, address, name,
 * nameKey }`, nibbles true where each byte holds four bits of it, `name` the name printed beside
 * one of its lines (Roland prints it beside the last) and `nameKey` that line.
 *
 * A block is `{ name, base, stride, instances, first, note }`: base and stride as hex ("10 00 01 00"),
 * null where the map does not give them; `first`, the number of its first instance as the manual
 * counts them; `note`, what was found or why not, in a sentence.
 */
export function readAddressMap(pages) {
  // Twice over: the first time for the names the tables of blocks give, so that the second can take
  // a block's name standing alone on its line, as later pages print them, for its heading.
  const names = scan(pages, []).tables.flatMap((t) => t.entries.map((e) => entryParts(e.name).base));
  const { tables, blockOf, blockRows, headings, multi } = scan(pages, names);
  const blocks = new Map();
  const resolving = new Set();
  // The start of a block, and how it repeats: followed up the chain of tables by name.
  const resolve = (name) => {
    if (blocks.has(name)) return blocks.get(name);
    const none = (note) => ({ name, base: null, stride: null, instances: 1, first: null, note });
    if (resolving.has(name)) return none('The map names this block inside itself.');
    resolving.add(name);
    const found = [];
    for (const t of tables) {
      const hits = t.entries.map((e) => ({ e, m: matchEntry(e.name, name) })).filter((x) => x.m);
      if (hits.length) found.push({ t, hits });
    }
    let out;
    if (!found.length) {
      out = none(`No table of blocks names \u201c${name}\u201d, so where it starts is not known.`);
    } else {
      // A Temporary block before the rest; then the first table that names it.
      found.sort((a, b) => Number(b.hits.some((x) => x.m.temporary)) - Number(a.hits.some((x) => x.m.temporary)));
      const { t, hits } = found[0];
      let parent = { base: '00', bytes: [0], stride: null, instances: 1, note: '' };
      let via = '';
      if (t.heading) {
        parent = resolve(t.heading);
        via = t.heading;
      }
      if (t.heading && !parent.base) {
        out = none(`It is inside \u201c${t.heading}\u201d, whose start is not known.`);
      } else {
        const numbered = hits.filter((x) => x.m.n != null).sort((a, b) => a.m.n - b.m.n);
        const one = hits.find((x) => x.m.n == null) ?? numbered[0];
        const base = add7(parent.bytes, one.e.bytes);
        const width = Math.max(base.length, 1);
        let stride = null;
        let instances = 1;
        let first = null;
        let note = '';
        if (!hits.some((x) => x.m.n == null) && numbered.length >= 2) {
          const [a, b] = numbered;
          const step = (value(b.e.bytes) - value(a.e.bytes)) / (b.m.n - a.m.n);
          const even = Number.isInteger(step) && step > 0
            && numbered.every((x) => value(x.e.bytes) === value(a.e.bytes) + step * (x.m.n - a.m.n));
          if (even) {
            stride = hex(bytesOf(step, width));
            first = a.m.n;
            instances = numbered[numbered.length - 1].m.n - a.m.n + 1;
          } else {
            note = `The numbered ${name} blocks are not evenly spaced, so only the first is read.`;
          }
        } else if (numbered.length === 1) {
          first = numbered[0].m.n;
        }
        if (parent.instances > 1) {
          const also = `\u201c${via}\u201d comes ${parent.instances} times; this is inside the first.`;
          note = note ? `${note} ${also}` : also;
        }
        out = { name, base: hex(base), bytes: base, stride, instances, first, note, via: via || null, page: one.e.page };
      }
    }
    resolving.delete(name);
    blocks.set(name, out);
    return out;
  };
  for (const name of headings) if ([...blockOf.values()].includes(name)) resolve(name);
  // The same values by the line their name is on, where that is a later line than their address.
  const named = new Map([...multi.values()].filter((v) => v.nameKey && v.nameKey !== v.start).map((v) => [v.nameKey, v]));
  return { blocks, blockOf, blockRows, multi, named };
}

/** One pass over the map's lines: its tables of blocks, and the block each parameter line is in. */
function scan(pages, named) {
  const tables = [];
  const blockOf = new Map();
  const blockRows = new Set();
  const headings = new Set();
  const multi = new Map();
  let heading = null;
  let table = null;
  let inMap = false;
  let open = null;
  for (const page of pages ?? []) {
    for (const line of page.lines ?? []) {
      const text = norm(line.text);
      if (!text) continue;
      // The bytes of a "#" value, one a line under its address: "|   | 0000 bbbb |".
      const more = CONTINUED.exec(text);
      if (open && more) {
        open.bytes += 1;
        open.nibbles &&= NIBBLE.test(more[1]);
        const named = norm(text.slice(more[0].length).replace(/\|/g, ' '));
        if (named && !open.nameKey) { open.nameKey = lineKey(page.number, line); open.name = named; }
        continue;
      }
      if (open && ROW.test(text)) open = null;
      if (MAP_START.test(text) && !ROW.test(text)) { inMap = true; heading = null; table = null; continue; }
      if (!inMap) continue;
      const h = HEADING.exec(text);
      const bare = !h && !text.includes('|') && text.split(' ').length <= 8 && /^[A-Za-z]/.test(text)
        && named.some((n) => sameName(clean(text), n));
      if ((h && h[1].split(' ').length <= 7) || bare) {
        heading = norm(h ? h[1] : text);
        headings.add(heading);
        table = null;
        continue;
      }
      if (ELIDED.test(text)) { if (table) table.elided = true; continue; }
      const row = ROW.exec(text);
      if (!row) continue;
      const bytes = row[1].trim().split(/\s+/).map((b) => parseInt(b, 16));
      if (bytes.some((b) => b > 0x7f)) continue;
      const rest = row[2];
      const key = lineKey(page.number, line);
      if (BITS.test(rest)) {
        if (heading) blockOf.set(key, heading);
        if (/^\|?\s*#/.test(text)) {
          const named = norm(rest.slice(rest.search(BITS) + BITS.exec(rest)[0].length).replace(/\|/g, ' '));
          open = {
            start: key, bytes: 1, nibbles: NIBBLE.test(BITS.exec(rest)[0]), address: bytes, read: row[1].trim(),
            ...(named ? { nameKey: key, name: named } : {}),
          };
          multi.set(key, open);
        }
        table = null;
        continue;
      }
      const name = norm(rest.replace(/\|.*$/, ''));
      if (!name || SIZE.test(name)) continue;
      if (!table || table.heading !== heading) {
        table = { heading, entries: [], elided: false };
        tables.push(table);
      }
      table.entries.push({ name, bytes, page: page.number, line: line.line });
      blockRows.add(key);
    }
  }
  return { tables, blockOf, blockRows, headings, multi };
}

/** A block in a sentence, for a row's notes: where it starts and how it repeats. */
export function describeBlock(block) {
  if (!block.base) return `In \u201c${block.name}\u201d. ${block.note}`;
  const times = block.instances > 1 ? `, ${block.instances} of them ${block.stride} apart` : '';
  return `In \u201c${block.name}\u201d, which starts at ${block.base}${times}.${block.note ? ` ${block.note}` : ''}`;
}

/** The address a parameter has on the device: its block's start plus the address the table prints. */
export function deviceAddress(block, relative) {
  if (!block?.base) return null;
  return hex(add7(block.base.split(' ').map((b) => parseInt(b, 16)), relative));
}
