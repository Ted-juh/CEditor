/**
 * A manual's dumps, read from its pages: the tables that say where each parameter sits in a dump
 * ("3   0..127   -64..+63   Osc 1 Detune"), the packing that fits eight-bit data into MIDI's seven
 * ("Data is packed in 8 byte packets, with the MS bit stripped from 7 parameter bytes"), and each dump
 * message the format reader found (manualFormat.js) put together with its table: where its data
 * starts, how many bytes it holds, its checksum, the request that asks for it.
 *
 * Three layouts are read, one per maker met so far:
 *   - A table under a header whose first column is the byte's index (Waldorf's "Index Range Value
 *     Parameter", Sequential's "Param NRPN Range Description").
 *   - A table drawn in ASCII with '|' between its columns, its rows the byte's number, a name and a
 *     value ("| 20 | Delay Time | 0~127 |"), a byte shared by fields given by its bits ("14 B3~7"),
 *     and a block of rows repeated at more than one place ("38~145 TIMBRE1 DATA (TABLE 2)", Korg's).
 *   - The packing as words and a diagram of which bit goes where.
 *
 * Like everything else read from a manual, all of it is a candidate: a dump from the synth is what
 * confirms a layout (Capture).
 */

const norm = (s) => String(s ?? '').replace(/[\u2010-\u2015\u2212]/g, '-').replace(/\u00a0/g, ' ').replace(/[\u2018\u2019]/g, "'").replace(/[\u201c\u201d]/g, '"').replace(/\s+/g, ' ').trim();
const isBorder = (text) => /^[\s\-=*+_|~.]+$/.test(text) && text.replace(/\s/g, '').length >= 3;

// --- Values ---------------------------------------------------------------------------------------

const NUM = String.raw`[+-]?\d+(?:\.\d+)?`;

/** "0..127", "0 - 127", "0~127", "0-103": a range of whole numbers sent. */
export function readSent(text) {
  const m = new RegExp(String.raw`^(${NUM})\s*(?:\.\.|~|-|to)\s*(${NUM})$`).exec(norm(text));
  if (!m) return null;
  const min = Number(m[1]);
  const max = Number(m[2]);
  if (!Number.isInteger(min) || !Number.isInteger(max) || max <= min) return null;
  return { min, max };
}

/**
 * What the synth shows: "-64..+63", "-200%..+196%", "0+/-50[cent]", "-127 to +127". A unit after
 * either end ("%", "[cent]", "cents") is kept.
 */
export function readShownValue(text) {
  const s = norm(text);
  let m = new RegExp(String.raw`^(${NUM})\s*\+\s*/\s*-\s*(\d+(?:\.\d+)?)\s*(?:\[([^\]]+)\]|([a-z%]+))?$`, 'i').exec(s);
  if (m) {
    const centre = Number(m[1]);
    const by = Number(m[2]);
    return withUnit({ min: centre - by, max: centre + by }, m[3] ?? m[4]);
  }
  m = new RegExp(String.raw`^(${NUM})\s*(%|[a-z]+)?\s*(?:\.\.|~|to|-)\s*(${NUM})\s*(?:\[([^\]]+)\]|(%|[a-z]+))?$`, 'i').exec(s);
  if (!m) return null;
  const min = Number(m[1]);
  const max = Number(m[3]);
  if (!(max > min)) return null;
  return withUnit({ min, max }, m[2] ?? m[4] ?? m[5]);
}

function withUnit(range, unit) {
  const u = norm(unit).replace(/^cents?$/i, 'cent');
  const decimals = Math.max(...[range.min, range.max].map((n) => (String(n).split('.')[1] ?? '').length));
  return { ...range, ...(u ? { unit: u } : {}), ...(decimals ? { precision: decimals } : {}) };
}

/** "64+/-50": a range sent written as its centre and reach. */
function readCentred(text) {
  const m = /^(\d+)\s*\+\s*\/\s*-\s*(\d+)$/.exec(norm(text));
  return m ? { min: Number(m[1]) - Number(m[2]), max: Number(m[1]) + Number(m[2]) } : null;
}

/** Labels with commas between ("on,off", "Cho/Flg,Ensemble,Phaser"). */
function labelList(text) {
  const parts = norm(text).replace(/,\s*$/, '').split(/\s*,\s*/);
  if (parts.length < 2 || parts.some((p) => !p || /^[+-]?\d+$/.test(p))) return null;
  return parts;
}

// --- Tables under a header ------------------------------------------------------------------------

const OFFSET_HEAD = /^(?:index|idx|param(?:eter)?\s*(?:#|no\.?|num(?:ber)?)?|byte\s*(?:#|no\.?|num(?:ber)?)?|offset|ofs|pos(?:ition)?)$/i;
const NAME_HEAD = /^(?:parameters?|name|description|function)$/i;
const NRPN_HEAD = /^nrpn\s*(?:#|no\.?|num(?:ber)?)?$/i;

/** The header's words in order, each with where it starts on the line. */
function headerWords(line) {
  const out = [];
  for (const cell of line.cells ?? []) {
    const text = norm(cell.text);
    const words = text.split(' ');
    const per = (cell.x1 - cell.x0) / Math.max(1, text.length);
    let at = 0;
    for (const word of words) {
      out.push({ word, x0: cell.x0 + at * per });
      at += word.length + 1;
    }
  }
  return out;
}

function readTableHeader(line) {
  const words = headerWords(line);
  if (words.length < 2 || words.length > 6 || !OFFSET_HEAD.test(words[0].word)) return null;
  const rest = words.slice(1);
  const name = rest.find((w) => NAME_HEAD.test(w.word));
  if (!name) return null;
  if (rest.some((w) => /\d/.test(w.word))) return null;
  return { offsetX: words[0].x0, nameX: name.x0, nrpn: rest.findIndex((w) => NRPN_HEAD.test(w.word)) };
}

/**
 * A heading near a table: the closest short line above its header that is not a sentence, with the
 * lines between as its introduction. "3.1 SDATA - Sound Data" gives the section 3.1.
 */
function titleAbove(lines, at) {
  const intro = [];
  for (let i = at - 1; i >= 0 && i >= at - 8; i -= 1) {
    const text = norm(lines[i].text);
    if (!text || isBorder(text)) continue;
    const heading = text.length <= 60 && !/[.:;,]$/.test(text) && !/^[a-z]/.test(text) && (lines[i].cells?.length ?? 1) === 1;
    if (heading && (intro.length === 0 || intro.length <= 5)) {
      return { title: text, line: lines[i].line, intro: intro.reverse().join(' '), section: /^(\d+(?:\.\d+)+)\s/.exec(text)?.[1] ?? null };
    }
    intro.push(text);
  }
  return { title: '', line: null, intro: intro.reverse().join(' '), section: null };
}

/**
 * A row's name cell split into the name and what follows it: "Osc 1 Octave, in steps of 12",
 * "Oscillator 1 Fine Tune; 0 = -50 cents", "Audio Out:".
 */
function nameAndRest(text) {
  const s = norm(text);
  const m = /^(.*?[a-z0-9)'])\s*[,;:]\s*(.*)$/i.exec(s);
  if (m && m[1].length >= 2 && /[a-z]/i.test(m[1])) return { name: m[1], rest: m[2] };
  return { name: s.replace(/[:,;]$/, ''), rest: '' };
}

const SKIP_NAME = /^(?:reserved|not\s*used?|unused|\(?dummy\s*bytes?\)?|n\/a|-+)$/i;

// Where a cell sits, by the header's own columns: a PDF's points and a text file's characters alike.
const inNameColumn = (cell, header) => cell.x0 >= header.nameX - (header.nameX - header.offsetX) * 0.25;
const inOffsetColumn = (cell, header) => cell.x0 < header.offsetX + (header.nameX - header.offsetX) * 0.5;

/** One table under a header, from its header to the first line that is none of its. */
function readHeaderTable(pages, p, i, header) {
  const page = pages[p];
  const above = titleAbove(page.lines, i);
  const table = {
    kind: 'indexed', page: page.number, line: page.lines[i].line, ...above, rows: [], refs: [],
    columns: { nrpn: header.nrpn >= 0 },
  };
  let row = null;
  let last = -1;
  let miss = 0;
  let pageIndex = p;
  let lineIndex = i + 1;
  const finish = () => { if (row) table.rows.push(...spread(row)); row = null; };
  while (pageIndex < pages.length) {
    const here = pages[pageIndex];
    if (lineIndex >= here.lines.length) { pageIndex += 1; lineIndex = 0; continue; }
    const line = here.lines[lineIndex];
    lineIndex += 1;
    const text = norm(line.text);
    if (!text || isBorder(text)) continue;
    const cells = (line.cells ?? []).map((c) => ({ ...c, text: norm(c.text) })).filter((c) => c.text);
    const first = cells[0]?.text ?? '';
    // "120 - 135": a run of bytes, one value each ("Sequence Track1, steps 1-16").
    const run = /^(\d{1,5})\s*-\s*(\d{1,5})$/.exec(first);
    const n = /^\d{1,5}$/.test(first) ? Number(first) : run && Number(run[2]) > Number(run[1]) ? Number(run[1]) : null;
    // A row: its index past the one above, left of the names (a value under a name is "0 Stereo"),
    // and more cells than the index alone.
    if (n != null && n > last && n - last <= 64 && cells.length >= 2 && inOffsetColumn(cells[0], header)) {
      finish();
      last = run ? Number(run[2]) : n;
      miss = 0;
      row = readIndexedRow(run ? [{ ...cells[0], text: String(n) }, ...cells.slice(1)] : cells, header, table, here, line, n);
      if (run) row.span = Number(run[2]) - n + 1;
      continue;
    }
    // A line under the row: its values one a line ("0 Stereo"), or its description carried on.
    // A name on its own, for a row above that had none ("106  0..127 -200%..+196%" … "Filter 2 Keytrack").
    if (cells.length === 1 && inNameColumn(cells[0], header) && /^[A-Za-z]/.test(first)) {
      const waiting = [...table.rows, row].find((r) => r?.needsName && r.page === here.number);
      if (waiting) {
        const split = nameAndRest(first);
        waiting.name = split.name;
        waiting.description = norm(`${split.rest} ${waiting.description}`);
        waiting.notes.push('Its name is printed apart from its number on the page: check that the two belong together.');
        delete waiting.needsName;
        continue;
      }
    }
    // A page's number alone at its foot.
    if (cells.length === 1 && /^\d{1,3}$/.test(first) && (n == null || n <= last || inNameColumn(cells[0], header)) && !(row && inNameColumn(cells[0], header))) continue;
    if (row && here.number - row.page <= 1 && cells[0] && inNameColumn(cells[0], header)) {
      const option = /^(\d{1,3})\s+([A-Za-z].*)$/.exec(cells.map((c) => c.text).join(' '));
      if (option && !/^(?:to|thru|through)\s*\d/i.test(option[2])) row.options.push({ wire: Number(option[1]), label: norm(option[2]) });
      else row.description = norm(`${row.description} ${text}`);
      continue;
    }
    miss += 1;
    // A page's running head or foot, between a table's rows on two pages.
    if (pageIndex !== p && lineIndex <= 4 && miss <= 4) continue;
    if (row && here.number !== row.page && miss <= 6) continue;
    if (miss >= 2 || n != null || /^\d+(?:\.\d+)+\s/.test(text)) break;
  }
  finish();
  // The program's name, a letter a byte ("363  32..127  ASCII  Name Char"): text, not values to set.
  const text = table.rows.filter((r) => r.name && /\bname\b/i.test(r.name) && /\bascii\b/i.test(`${r.description} ${r.text}`));
  if (text.length) table.text = { from: Math.min(...text.map((r) => r.offset)), to: Math.max(...text.map((r) => r.offset)) };
  table.rows = table.rows.filter((r) => r.name && !text.includes(r));
  for (const r of table.rows) {
    if (r.labels && r.range && r.labels.length === r.range.max - r.range.min + 1) {
      r.options = r.labels.map((label, k) => ({ wire: r.range.min + k, label }));
    }
    wholeOptions(r);
  }
  return table;
}

/**
 * Named values that are not every value the row sends ("126 Reset, 127 Rest" of 0 - 127) are said in
 * its description: a list of choices has a name for each.
 */
function wholeOptions(row) {
  if (!row.options.length || !row.range) return;
  const span = row.range.max - row.range.min + 1;
  if (row.options.length === span && row.options.every((o) => o.wire >= row.range.min && o.wire <= row.range.max)) return;
  row.description = norm(`${row.description} ${row.options.map((o) => `${o.wire} ${o.label}`).join(', ')}`);
  row.options = [];
}

/**
 * A row over a run of bytes as a row for each: "Sequence Track1, steps 1-16" over 120 - 135 is
 * "Sequence Track1 Step 1" at 120 and on, its NRPNs counted on beside it. Text over a run ("Name
 * characters 1-16, in ASCII format") is the program's name, not values to set one at a time.
 */
function spread(row) {
  if (!row.span) return [row];
  if (!row.name || /\bascii\b|\bname\b.*\bchar/i.test(`${row.name} ${row.description}`)) return [];
  const steps = /\b(steps?|notes?|chars?|characters?)\s*(\d+)\s*-\s*(\d+)/i.exec(row.description);
  const word = steps ? steps[1].replace(/s$/i, '').replace(/^./, (c) => c.toUpperCase()) : '';
  const startAt = steps ? Number(steps[2]) : 1;
  const out = [];
  for (let k = 0; k < row.span; k += 1) {
    const { span, ...one } = row;
    void span;
    out.push({
      ...one, offset: row.offset + k, name: `${row.name} ${word ? `${word} ` : ''}${startAt + k}`,
      nrpn: row.nrpn != null ? row.nrpn + k : null, description: k ? '' : row.description,
      notes: [...row.notes, `One of a run of ${row.span} bytes, ${row.offset} to ${row.offset + row.span - 1}, printed as one row.`],
    });
  }
  return out;
}

function readIndexedRow(cells, header, table, page, line, offset) {
  const row = {
    offset, name: '', range: null, shown: null, options: [], labels: null, nrpn: null, description: '', notes: [],
    page: page.number, line: line.line, bbox: line.bbox, text: norm(line.text),
  };
  let rest = cells.slice(1);
  if (header.nrpn >= 0 && rest.length >= 2 && /^\d{1,5}(?:\s*-\s*\d{1,5})?$/.test(rest[0].text)) {
    row.nrpn = Number(rest[0].text.split('-')[0]);
    rest = rest.slice(1);
  }
  const lastCell = rest.at(-1);
  const nameCell = lastCell && inNameColumn(lastCell, header) ? lastCell : null;
  const valueCells = nameCell ? rest.slice(0, -1) : rest;
  let more = '';
  if (!nameCell) {
    if (valueCells.length === 1 && SKIP_NAME.test(valueCells[0].text)) return { ...row, name: '' };
    // Its name printed further down the page, with the others' (a PDF whose text runs that way).
    row.needsName = true;
  } else {
    const split = nameAndRest(nameCell.text);
    if (SKIP_NAME.test(split.name)) return { ...row, name: '' };
    row.name = split.name;
    row.description = split.rest;
    more = split.rest;
  }
  // "0..127 -64..+63", "0..1 on,off", "0..11 see 4.2", "0 - 120": sent, then shown, labels or a note.
  const tokens = valueCells.map((c) => c.text).join(' ');
  const sent = /^([+-]?\d+\s*(?:\.\.|~|-)\s*[+-]?\d+)\s*(.*)$/.exec(tokens);
  if (sent) {
    row.range = readSent(sent[1]);
    const after = norm(sent[2]);
    if (after) {
      const shown = readShownValue(after);
      const labels = labelList(after);
      if (shown && !(shown.min === row.range?.min && shown.max === row.range?.max && !shown.unit)) row.shown = shown;
      else if (labels) row.labels = labels;
      else if (/^see\s/i.test(after)) row.notes.push(`Its values are listed in ${after.replace(/^see\s+/i, '')}.`);
      else if (!shown) row.description = norm(`${after} ${row.description}`);
    }
  }
  // "Mod 3 Amount; -127 to +127": what the synth shows, after the name.
  if (!row.shown && row.range) {
    const shown = readShownValue(more.replace(/^.*?(?=[+-]?\d)/, ''));
    if (shown && shown.min < 0) row.shown = shown;
  }
  return row;
}

// --- Tables drawn in ASCII ------------------------------------------------------------------------

const TABLE_TITLE = /^TABLE\s+(\d+)\s*:\s*(.+)$/i;

/** The cells of an ASCII table's line: the text between its '|', blanks kept in place. */
function asciiCells(text) {
  if (!text.includes('|')) return null;
  const parts = text.split('|').slice(1, -1).map((p) => norm(p));
  return parts.length ? parts : null;
}

function readAsciiTable(pages, p, i, number, title) {
  const page = pages[p];
  const table = { kind: 'ascii', page: page.number, line: page.lines[i].line, title: norm(`TABLE ${number}: ${title}`), number, section: null, intro: '', rows: [], refs: [] };
  let offset = null;
  let row = null;
  let gaps = 0;
  let section = '';
  const finish = () => { if (row) table.rows.push(row); row = null; };
  for (let k = i + 1; k < page.lines.length; k += 1) {
    const line = page.lines[k];
    const text = String(line.text ?? '');
    if (TABLE_TITLE.test(norm(text))) break;
    const cells = asciiCells(text);
    if (!cells) {
      if (norm(text) && !isBorder(norm(text))) gaps += 1;
      if (gaps >= 2) break;
      continue;
    }
    gaps = 0;
    if (cells.every((c) => !c || isBorder(c))) continue;
    const [place, name = '', value = ''] = cells;
    // "| 38~145 | TIMBRE1 DATA | Timbre parameter (TABLE 2) |": another table, at a place of its own.
    const ref = /^(\d+)\s*~\s*(\d+)$/.exec(place);
    const refTable = /\(TABLE\s+(\d+)\)/i.exec(`${name} ${value}`);
    if (ref && refTable) {
      finish();
      table.refs.push({ from: Number(ref[1]), to: Number(ref[2]), name: norm(name), table: Number(refTable[1]), page: page.number, line: line.line });
      continue;
    }
    const at = /^(\+)?(\d{1,5})(?:\s+B(\d)\s*(?:[~,]\s*(\d))?)?$/.exec(place);
    const bitsOnly = /^B(\d)\s*(?:[~,]\s*(\d))?$/.exec(place);
    if (at || (bitsOnly && offset != null)) {
      finish();
      if (at) offset = { n: Number(at[2]), relative: !!at[1] };
      const lo = at ? at[3] : bitsOnly[1];
      const hi = at ? at[4] : bitsOnly[2];
      const bits = lo != null ? { from: Math.min(Number(lo), Number(hi ?? lo)), to: Math.max(Number(lo), Number(hi ?? lo)) } : null;
      if (!name || SKIP_NAME.test(name)) { row = null; continue; }
      row = {
        offset: offset.n, relative: offset.relative, ...(bits ? { bits } : {}), name: norm(name), section, range: null, shown: null,
        options: [], labels: null, nrpn: null, description: '', notes: [], valueText: value,
        page: page.number, line: line.line, bbox: line.bbox, text: norm(text),
      };
      continue;
    }
    // A value carried onto the next line ("|  |  |     L/R Delay  |"), or a group's title.
    if (!place && !name && value && row) { row.valueText = `${row.valueText} ${value}`; continue; }
    // "|  DELAY FX  |": the title of the rows under it.
    if (place && !name && !value) { finish(); section = /\d/.test(place) && !/[a-z]{3}/i.test(place) ? section : groupName(place.replace(/\(.*$/, '')); continue; }
    // "0~11 | program name | ASCII code": a run of bytes, text the reader does not split.
    finish();
  }
  finish();
  for (const r of table.rows) { readAsciiValue(r); wholeOptions(r); }
  table.rows = joinPairs(table.rows.filter((r) => r.name));
  return table;
}

/**
 * "tempo (MSB)" at 30 and "(LSB)" at 31: one value over two bytes, the high byte first.
 */
function joinPairs(rows) {
  const out = [];
  for (let k = 0; k < rows.length; k += 1) {
    const r = rows[k];
    const next = rows[k + 1];
    if (/\(MSB\)\s*$/i.test(r.name) && next && /^\(?LSB\)?$/i.test(next.name) && next.offset === r.offset + 1 && !r.bits && !next.bits) {
      out.push({ ...r, name: r.name.replace(/\s*\(MSB\)\s*$/i, ''), size: 2, description: norm(`${r.description} ${next.description}`) });
      k += 1;
    } else out.push(r);
  }
  return out;
}

/**
 * An ASCII table's value cell: "0~127", "0,1=Off,On", "0~2=Cho/Flg,Ensemble,Phaser",
 * "64+/-50=0+/-50[cent]", "0~7=Saw~Audio In  *T-2", "0~99=0~99[cent] (use Unison Mode)".
 */
function readAsciiValue(row) {
  let text = norm(row.valueText).replace(/\s*\*T-\d+\s*$/, '');
  delete row.valueText;
  const aside = /\s*\(([^)]*)\)\s*$/.exec(text);
  if (aside && !/=/.test(aside[1])) { row.description = aside[1]; text = text.slice(0, aside.index); }
  const [left, right = ''] = text.split(/=(.*)/s).map(norm);
  const list = /^\d+(?:\s*,\s*\d+)+$/.test(left) ? left.split(/\s*,\s*/).map(Number) : null;
  row.range = readSent(left) ?? readCentred(left) ?? (list ? { min: Math.min(...list), max: Math.max(...list) } : null);
  if (!right) return;
  const labels = labelList(right);
  if (list && labels && labels.length === list.length) {
    row.options = list.map((wire, k) => ({ wire, label: labels[k] }));
    return;
  }
  if (row.range && labels && labels.length === row.range.max - row.range.min + 1) {
    row.options = labels.map((label, k) => ({ wire: row.range.min + k, label }));
    return;
  }
  const shown = readShownValue(right);
  if (shown && row.range) {
    if (!(shown.min === row.range.min && shown.max === row.range.max && !shown.unit)) row.shown = shown;
    return;
  }
  row.description = norm(`${right} ${row.description}`);
}

// --- Reading the tables ---------------------------------------------------------------------------

/**
 * Every dump table in the manual's pages: `{ kind, title, section, number, intro, page, line, rows,
 * refs, columns }`, each row `{ offset, bits?, relative?, name, range, shown, options, labels, nrpn,
 * description, notes, page, line, bbox, text }`.
 */
export function readDumpTables(pages) {
  const tables = [];
  const lists = new Map();
  const list = pages ?? [];
  for (let p = 0; p < list.length; p += 1) {
    const page = list[p];
    if (page.imageOnly && !page.scanned) continue;
    for (let i = 0; i < page.lines.length; i += 1) {
      const line = page.lines[i];
      const text = norm(line.text);
      const ascii = TABLE_TITLE.exec(text);
      if (ascii) {
        const table = readAsciiTable(list, p, i, Number(ascii[1]), ascii[2]);
        if (table.rows.length || table.refs.length) tables.push(table);
        continue;
      }
      const header = readTableHeader(line);
      if (!header) continue;
      const table = readHeaderTable(list, p, i, header);
      if (table.rows.length < 3) continue;
      // A table of values and what each is called ("4.2 FM Sources": 0 off, 1 Osc 1, …) is a list a
      // parameter's row points at ("0..11 see 4.2"), not a dump's. One whose rows are a message's
      // bytes ("0  EXC  F0h  Marks Start of SysEx") is the format reader's.
      const ranged = table.rows.filter((r) => r.range).length;
      if (ranged >= table.rows.length * 0.6) tables.push(table);
      else if (!ranged && table.section && !table.rows.some((r) => /\b(?:sysex|exclusive|checksum|device id)\b/i.test(r.name))) {
        lists.set(table.section, table);
      }
    }
  }
  // "see 4.2": the values named by the list, where the list holds one name for each value sent.
  for (const table of tables) {
    for (const row of table.rows) {
      const see = row.notes.map((n) => /^Its values are listed in (\d+(?:\.\d+)+)/.exec(n)?.[1]).find(Boolean);
      const list = see && lists.get(see);
      if (!list || !row.range || row.options.length) continue;
      const named = list.rows.filter((r) => r.offset >= row.range.min && r.offset <= row.range.max);
      if (named.length === row.range.max - row.range.min + 1) {
        row.options = named.map((r) => ({ wire: r.offset, label: r.name }));
        row.notes = row.notes.map((n) => (n.startsWith('Its values are listed') ? `Its values named from the list in ${see} (page ${list.page}).` : n));
      }
    }
  }
  return tables;
}

/** The byte a table ends before: past its last row, or its last block of another table. */
export function tableExtent(table, tables = []) {
  const ends = table.rows.filter((r) => !r.relative).map((r) => r.offset + 1);
  for (const ref of table.refs) ends.push(ref.to + 1);
  for (const r of table.rows.filter((x) => x.relative)) ends.push(r.offset + 1);
  void tables;
  return ends.length ? Math.max(...ends) : 0;
}

/**
 * The rows of a dump's table with every place made absolute: a table that another one places more
 * than once ("TIMBRE1 DATA" at 38, "TIMBRE2 DATA" at 146) gives a row for each, grouped by the name
 * it is placed under. Rows of a table only placed by others, and the tables placed whole ("Prog A01
 * … Prog H16", a bank of programs), are not the table's own.
 */
export function placedRows(table, tables, notes = []) {
  const own = table.rows.filter((r) => !r.relative).map((r) => ({ ...r, group: r.section ?? '' }));
  const placed = [];
  const taken = [];
  for (const ref of table.refs) {
    const inner = tables.find((t) => t.number === ref.table && t !== table);
    if (!inner || inner.refs.length) continue;
    // The same bytes laid out another way ("VOCODER DATA" over TIMBRE1's, in Vocoder mode): which one
    // a dump holds another byte says, so the first is laid out and the other left.
    const over = taken.find((t) => ref.from <= t.to && t.from <= ref.to);
    if (over) {
      notes.push(`Bytes ${ref.from} to ${ref.to} also hold ${groupName(ref.name)} (TABLE ${ref.table}) in place of ${over.name}: only ${over.name} is laid out.`);
      continue;
    }
    const group = groupName(ref.name);
    taken.push({ from: ref.from, to: ref.to, name: group });
    for (const r of inner.rows) {
      const name = r.section && !r.name.toLowerCase().startsWith(r.section.toLowerCase()) ? `${r.section} ${r.name}` : r.name;
      placed.push({ ...r, name, offset: ref.from + r.offset, relative: false, group });
    }
  }
  return [...own, ...placed].sort((a, b) => a.offset - b.offset || (b.bits?.to ?? 7) - (a.bits?.to ?? 7));
}

/** A table only of others placed again and again ("Prog A01" … "Prog H16"): a bank of them. */
export function isBank(table) {
  return !table.rows.length && table.refs.length >= 3 && new Set(table.refs.map((r) => r.table)).size === 1;
}

/** "TIMBRE1 DATA" as a group: "Timbre 1". */
function groupName(text) {
  const s = norm(text).replace(/\s*data$/i, '');
  return s.toLowerCase().replace(/(^|\s)([a-z])/g, (_, a, b) => a + b.toUpperCase()).replace(/([a-z])(\d)/gi, '$1 $2');
}

// --- Packing --------------------------------------------------------------------------------------

/** The bytes a run of `n` eight-bit bytes takes, seven at a time with their top bits in an eighth. */
export function packedLength(n, group = 7) {
  return Math.floor(n / group) * (group + 1) + (n % group ? (n % group) + 1 : 0);
}

const PACK_WORDS = /packed|\bms\s*bit|\bmsb?s?\b.*\b(?:stripped|packed|eighth)|8\s*byte\s*["\u201c]?packets|1\s*set\s*=\s*8\s*bit\s*x\s*7\s*byte|7\s*bit\s*x\s*8\s*byte|dump data conversion/i;

/**
 * How the manual packs eight-bit data into seven-bit MIDI bytes, if it does: `{ packed, groupSize,
 * order, words, diagram, counts }`. The order comes from the diagram of the packed byte: its top bit
 * the first byte's ("A7 B7 … G7", `msb-high-first`) or the last's ("G7 F7 … A7", "7n+6,5,4,…,0",
 * `msb-low-first`). Each count the manual gives ("256 bytes expanded to 293", "254Bytes … =>
 * 291Bytes") is checked against seven in eight.
 */
export function readPacking(pages) {
  const words = [];
  const counts = [];
  let diagram = null;
  for (const page of pages ?? []) {
    if (page.imageOnly && !page.scanned) continue;
    for (const line of page.lines) {
      const text = norm(line.text);
      if (!text) continue;
      if (PACK_WORDS.test(text) && words.length < 8) words.push({ page: page.number, line: line.line, text });
      const count = /(\d{2,6})\s*bytes?\b.*?(?:expanded\s*to|=>|->)\s*(\d{2,6})\s*(?:midi\s*)?bytes?/i.exec(text)
        ?? /(\d{2,6})\s*(?:program\s*)?(?:data\s*)?bytes?\s*.*?\b(\d{2,6})\s*midi\s*bytes/i.exec(text);
      if (count) {
        const unpacked = Number(count[1]);
        const packed = Number(count[2]);
        if (packed > unpacked) counts.push({ page: page.number, line: line.line, text, unpacked, packed, fits: packedLength(unpacked) === packed });
      }
      if (!diagram) {
        // "00 G7 F7 E7 D7 C7 B7 A7": the eighth byte, its bits named after the bytes they came from.
        const letters = /\b0{1,2}\s+((?:[A-G]7\s+){6}[A-G]7)\b/.exec(text);
        if (letters) {
          const seq = letters[1].split(/\s+/).map((t) => t.charCodeAt(0) - 65);
          if (seq.every((v, k) => v === 6 - k)) diagram = { page: page.number, line: line.line, text, order: 'msb-low-first' };
          else if (seq.every((v, k) => v === k)) diagram = { page: page.number, line: line.line, text, order: 'msb-high-first' };
        }
        // "7n+6,5,4,3,2,1,0" under the eighth byte's bits, the top one first.
        const korg = /7n\s*\+\s*(\d)\s*((?:,\s*\d\s*){6})/.exec(text);
        if (korg) {
          const seq = [korg[1], ...korg[2].split(',').map((t) => t.trim()).filter(Boolean)].map(Number);
          if (seq.every((v, k) => v === 6 - k)) diagram = { page: page.number, line: line.line, text, order: 'msb-low-first' };
          else if (seq.every((v, k) => v === k)) diagram = { page: page.number, line: line.line, text, order: 'msb-high-first' };
        }
      }
    }
  }
  const packed = !!(diagram || counts.some((c) => c.fits) || words.length >= 2);
  return { packed, groupSize: 7, order: diagram?.order ?? null, words, diagram, counts };
}

// --- Dumps ----------------------------------------------------------------------------------------

const QUIET = new Set(['data', 'dump', 'dumps', 'request', 'transmit', 'sysex', 'message', 'exclusive', 'the', 'of', 'in', 'a', 'an', 'and', 'here', 'idm', 'parameter', 'parameters']);
const wordsOf = (text) => new Set(norm(text).toLowerCase().split(/[^a-z0-9]+/).filter((w) => w.length >= 3 && !QUIET.has(w)));

/** The NOTEs of a Korg-style manual: "NOTE 1: CURRENT PROGRAM … DUMP FORMAT", its table and sizes. */
function readNotes(pages) {
  const notes = new Map();
  for (const page of pages ?? []) {
    const lines = page.lines;
    for (let i = 0; i < lines.length; i += 1) {
      const m = /^NOTE\s+(\d+)\s*:\s*(.*)$/i.exec(norm(lines[i].text));
      if (!m) continue;
      const body = [m[2]];
      for (let k = i + 1; k < lines.length && k <= i + 4; k += 1) {
        const t = norm(lines[k].text);
        if (!t || /^NOTE\s+\d+/i.test(t)) break;
        body.push(t);
      }
      const text = body.join(' ');
      const table = /\(TABLE\s+(\d+)\)/i.exec(text);
      const size = /^(\d{2,6})\s*bytes\b/i.exec(norm(body[1] ?? ''));
      notes.set(Number(m[1]), { number: Number(m[1]), page: page.number, line: lines[i].line, text, table: table ? Number(table[1]) : null, size: size ? Number(size[1]) : null });
    }
  }
  return notes;
}

/** A shape's diagram's lines, as they were read (its `text`, one line per row). */
const diagramLines = (shape) => String(shape.text ?? '').split('\n').map(norm);

/**
 * The table a dump's data is laid out in: the one its diagram points at ("see 3.1", a NOTE that
 * names a TABLE), else the one whose title and introduction share the dump's words ("Edit Buffer
 * Data" and "the program and edit buffer dumps"). `{ table, why }`, or null.
 */
function tableFor(shape, tables, notes) {
  const lines = diagramLines(shape);
  for (const line of lines) {
    const see = /\bsee\s+(\d+(?:\.\d+)+)/i.exec(line);
    if (see) {
      const t = tables.find((x) => x.section === see[1]);
      if (t) return { table: t, why: `The diagram says "${line}".` };
      // "5-59  GDATA  see 3.6", where the table of GDATA is 3.2: the data's name, not the number.
      const label = /^\d{1,4}\s*-\s*\d{1,5}\s+([A-Z][A-Z0-9]{2,})\b/.exec(line)?.[1];
      const named = label && tables.find((x) => new RegExp(String.raw`\b${label}\b`).test(x.title));
      if (named) return { table: named, why: `The diagram says "${line}"; the table of ${label} is ${named.section ?? named.title}.`, mismatch: true };
    }
    const note = /\(NOTE\s+([\d,\s]+)\)/i.exec(line);
    if (note) {
      for (const n of note[1].split(',').map((x) => Number(x.trim()))) {
        const entry = notes.get(n);
        const t = entry?.table != null ? tables.find((x) => x.number === entry.table) : null;
        if (t) return { table: t, why: `The diagram points at NOTE ${n}, which names TABLE ${entry.table}.`, note: entry };
      }
    }
  }
  const want = wordsOf(shape.commandName ?? shape.id);
  let best = null;
  for (const t of tables) {
    const have = wordsOf(`${t.title} ${t.intro}`);
    const shared = [...want].filter((w) => have.has(w));
    if (shared.length && shared.length === want.size && (!best || shared.length > best.shared.length)) best = { table: t, shared };
  }
  return best ? { table: best.table, why: `The table's title and introduction name the dump: ${best.shared.join(', ')}.` } : null;
}

/** The request that asks for a dump: the request sharing its words and its slot or bank. */
function requestFor(shape, shapes) {
  const want = wordsOf(shape.commandName ?? shape.id);
  const takes = (s) => ['slot', 'bank'].filter((r) => s.roles.includes(r)).join();
  let best = null;
  for (const s of shapes.filter((x) => x.request)) {
    const have = wordsOf(s.commandName ?? s.id);
    const shared = [...want].filter((w) => have.has(w)).length;
    const extra = [...have].filter((w) => !want.has(w)).length;
    if (!shared || takes(s) !== takes(shape)) continue;
    const score = shared * 10 - extra;
    if (!best || score > best.score) best = { shape: s, score };
  }
  return best?.shape ?? null;
}

/** The byte its data starts at: from the diagram ("7-389 SDATA") or by counting the bytes before. */
function dataPlace(shape) {
  for (const line of diagramLines(shape)) {
    const m = /^(\d{1,4})\s*-\s*(\d{1,5})\s+\S+/.exec(line);
    if (m) return { offset: Number(m[1]), size: Number(m[2]) - Number(m[1]) + 1, why: `"${line}"` };
  }
  const at = shape.roles.indexOf('data');
  return at < 0 ? null : { offset: at, size: null, why: 'counted' };
}

/** The bytes a diagram says its data holds: "256 bytes expanded to 293 MIDI bytes". */
function statedSize(shape) {
  for (const line of diagramLines(shape)) {
    const m = /(\d{2,6})\s*bytes\b/i.exec(line);
    if (m) return { size: Number(m[1]), line };
  }
  return null;
}

const hex2 = (n) => n.toString(16).toUpperCase().padStart(2, '0');

/**
 * Each dump the manual's format draws (a shape with data in it, not a request), made whole from the
 * pages: `{ shape, id, name, kind, table, why, request, payload: { offset, size }, packed, wire,
 * checksum, prefix, rows, evidence, notes }`. `format` is readMessageFormat's; `packing`
 * readPacking's; `tables` readDumpTables'. The rows are the table's, every place absolute.
 */
export function readDumps(pages, format, { tables = readDumpTables(pages), packing = readPacking(pages) } = {}) {
  const notes = readNotes(pages);
  const shapes = format?.shapes ?? [];
  const model = format?.modelId?.bytes?.length ? format.modelId.bytes.map(hex2) : null;
  const dumps = [];
  for (const shape of shapes) {
    if (shape.request || !shape.roles.includes('data')) continue;
    // A message carrying one value ("Sound Parameter change") has an address or index: not a dump.
    if (shape.roles.includes('address')) continue;
    const link = tableFor(shape, tables, notes);
    const place = dataPlace(shape);
    if (!place) continue;
    const stated = statedSize(shape);
    const noteSize = link?.note?.size ?? null;
    const extent = link ? tableExtent(link.table, tables) : null;
    const size = place.size ?? noteSize ?? stated?.size ?? extent ?? null;
    const lines = diagramLines(shape).join(' ');
    const packedHere = packing.packed && (/packed|ms\s*bit/i.test(lines)
      || (/\(NOTE\s+[\d,\s]*\)/i.test(lines) && [...notes.values()].some((n) => /conversion/i.test(n.text) && new RegExp(String.raw`NOTE\s+[\d,\s]*\b${n.number}\b`, 'i').test(lines))));
    const evidence = [];
    if (place.size) evidence.push({ what: 'size', text: `The diagram gives the data as bytes ${place.offset} to ${place.offset + place.size - 1}: ${place.size} bytes.`, ok: true });
    else if (noteSize) evidence.push({ what: 'size', text: `NOTE ${link.note.number} gives ${noteSize} bytes.`, ok: true, page: link.note.page, line: link.note.line });
    else if (stated) evidence.push({ what: 'size', text: `The diagram says "${stated.line}".`, ok: true });
    if (link && size) {
      const ok = extent <= size;
      evidence.push({
        what: 'table', page: link.table.page, line: link.table.line,
        text: ok ? `The table ends at byte ${extent - 1}, inside the ${size} bytes.` : `The table runs to byte ${extent - 1}, past the ${size} bytes the dump holds.`,
        ok,
      });
    }
    const checksumAt = shape.roles.indexOf('checksum');
    const wire = size == null ? null : packedHere ? packedLength(size) : size;
    let checksum = null;
    if (checksumAt >= 0 && format.checksum?.type && format.checksum.type !== 'none' && wire != null) {
      const from = format.checksum.fromRole && format.checksum.fromRole !== 'data' ? Math.max(0, shape.roles.indexOf(format.checksum.fromRole)) : place.offset;
      checksum = { type: format.checksum.type, fromOffset: from, toOffset: place.offset + wire - 1, byteOffset: place.offset + wire };
    }
    // The bytes that name the message, up to the first that differ from one dump to the next.
    const prefix = [];
    let k = 0;
    for (const token of shape.template) {
      if (['$slot', '$bank', '$program', '$encodedValue', '$address', '$size', '$checksum'].includes(token)) break;
      if (token === '$modelId' && model) prefix.push(...model);
      else prefix.push(token);
      k += 1;
    }
    void k;
    const request = requestFor(shape, shapes);
    const layoutNotes = [];
    const bank = /\ball\b|\bbank\b/i.test(shape.commandName ?? '') || (link && (isBank(link.table) || link.table.refs.some((r) => isBank(tables.find((t) => t.number === r.table) ?? { rows: [1], refs: [] })))) ;
    const rows = link && !bank ? placedRows(link.table, tables, layoutNotes) : [];
    const kind = bank ? 'bank' : 'patch';
    dumps.push({
      shape: shape.id, id: shape.id, name: dumpName(shape), kind, page: shape.page, line: shape.line,
      table: link?.table ?? null, why: link?.why ?? null,
      request: request?.id ?? null,
      payload: { offset: place.offset, size },
      packed: packedHere, wire, checksum, prefix, rows, evidence,
      notes: [
        ...(link ? [] : ['No table of where each value sits was found for it: its bytes are kept, nothing laid out.']),
        ...layoutNotes,
        ...(link?.mismatch ? [`The diagram points at a section the table is not in: ${link.why}`] : []),
        ...(size == null ? ['The manual gives no size for its data.'] : []),
        ...(kind === 'bank' ? ['A dump of many programs at once: its table is the program\u2019s, repeated.'] : []),
        ...(link?.table.text ? [`Bytes ${link.table.text.from} to ${link.table.text.to} are the name, a letter a byte: not laid out as values.`] : []),
      ],
    });
  }
  return dumps;
}

function dumpName(shape) {
  const s = norm(shape.commandName ?? shape.id).replace(/^IDM\s+here\s+/i, '').replace(/^\S+\s+(?=\()/, '').replace(/^[A-Z]{3,5}\s+(?=[A-Z][a-z])/, '');
  const inside = /\(([^)]+)\)/.exec(s);
  const name = inside && !/request/i.test(inside[1]) ? inside[1] : s;
  return name.toLowerCase().replace(/(^|\s)([a-z])/g, (_, a, b) => a + b.toUpperCase());
}

/**
 * A layout's fields past the data its dump holds (a table that runs a byte longer than the diagram's
 * count, as the Blofeld's global data does) are left out, and the dump says which.
 */
export function trimLayout(dump) {
  const size = dump.message?.payload?.size;
  if (size == null || !dump.layout) return;
  const past = dump.layout.filter((e) => e.offset + (e.size ?? (e.codec?.slices ? Math.max(...e.codec.slices.map((x) => x.byte)) + 1 : 1)) > size);
  if (!past.length) return;
  dump.layout = dump.layout.filter((e) => !past.includes(e));
  dump.notes = `${dump.notes ? `${dump.notes} ` : ''}The manual's table places ${past.length === 1 ? past[0].param : `${past.length} fields`} past the ${size} bytes its dump holds: left out.`;
}

// --- Rows for the review, and their places in a profile's dumps -----------------------------------

/** Which table a row or dump came from: its page and line, the same from either side. */
export const tableKey = (table) => `${table.page}:${table.line}`;

/** The codec a row's place in a dump needs, beyond a byte of 0..127: bits, two bytes, eight bits. */
export function rowCodec(row) {
  const signed = (row.range?.min ?? 0) < 0;
  if (row.bits) return { type: 'bitslice', slices: [{ byte: 0, fromBit: row.bits.from, toBit: row.bits.to, valueShift: 0 }], ...(signed ? { signed: true } : {}) };
  if (row.size === 2) return { type: 'bitslice', slices: [{ byte: 0, fromBit: 0, toBit: 7, valueShift: 8 }, { byte: 1, fromBit: 0, toBit: 7, valueShift: 0 }], ...(signed ? { signed: true } : {}) };
  if (signed) return { type: 'bitslice', signed: true, slices: [{ byte: 0, fromBit: 0, toBit: 7, valueShift: 0 }] };
  if ((row.range?.max ?? 0) > 127) return { type: 'u8' };
  return null;
}

/**
 * The rows of every dump table, as the review's candidates: each table not placed inside another,
 * with the rows of those it places ("Timbre 1", "Timbre 2"). A row says where it sits (`dump`), and
 * its NRPN where the table gives one. Rows of a table placed whole as a bank are not repeated.
 */
export function dumpCandidates(pages, { tables = readDumpTables(pages) } = {}) {
  // Placed inside another table of values ("TIMBRE1 DATA (TABLE 2)"); a table only of others ("ALL
  // PROGRAM PARAMETER", "Prog A01" … "Prog H16") places nothing in a dump of one program.
  const placed = new Set(tables.filter((t) => t.rows.length).flatMap((t) => t.refs.map((r) => r.table)));
  const out = [];
  for (const table of tables) {
    if (table.number != null && placed.has(table.number)) continue;
    if (!table.rows.length) continue;
    const key = tableKey(table);
    for (const row of placedRows(table, tables)) {
      const codec = rowCodec(row);
      out.push({
        key: `dump:${key}:${row.offset}:${row.bits?.from ?? ''}`,
        page: row.page, line: row.line, kind: 'name', name: row.name, group: row.group ?? '', cc: null,
        range: row.range, ...(row.shown ? { shown: row.shown } : {}), options: row.options.length ? row.options : null, slashOptions: null,
        description: row.description ?? '', table: table.title, text: row.text, bbox: row.bbox, notes: [...row.notes], accepted: true,
        ...(row.nrpn != null ? { nrpn: row.nrpn } : {}),
        dump: { table: key, title: table.title, offset: row.offset, ...(row.bits ? { bits: row.bits } : {}), ...(row.size ? { size: row.size } : {}), ...(codec ? { codec } : {}) },
      });
    }
  }
  return out;
}
