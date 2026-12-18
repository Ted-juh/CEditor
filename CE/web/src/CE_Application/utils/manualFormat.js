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
const MORE = /^(?:\.{2,}|…|:|~|-{2,}|etc\.?)$/;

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
  if (/^[a-z]{2}$/.test(bare) || /^\$[a-z]{2}$/i.test(String(raw).trim())) return { kind: 'placeholder', name: bare.toLowerCase(), text: raw };
  if (/^(?:dev|devid|id|mdl|model|cmd)$/i.test(bare)) return { kind: 'placeholder', name: bare.toLowerCase(), text: raw };
  return null;
}

// A table's ruling (| and +---+) is not part of a byte, and binary is often printed in nibbles (1111 0000).
const tokensOf = (text) => String(text ?? '')
  .replace(/[|]|\+-[-+]*\+?/g, ' ')
  .replace(/\b([01]{4}) ([01a-z]{4})\b/g, '$1$2')
  .replace(/([0-9A-F]{2}H)(?=[0-9A-F]{2}H)/g, '$1 ')
  .split(/[\s,]+/).filter(Boolean);
/** A table row that only carries the column on down (| | |, :, ⋮): more of the same bytes. */
const isContinuation = (text) => /^[\s|:.⋮]+$/.test(text ?? '') && /[|:⋮]|\.{2,}/.test(text);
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
 * The byte diagrams and example messages on the pages: a run from F0 to F7 written across one line
 * (or wrapped onto the next two), or down a table a byte a row (Yamaha's and Korg's way: the byte in
 * hex and binary, what it is beside it). An example is a run with every byte given; a diagram has
 * placeholders. Each keeps its page and line, and a diagram written down a table keeps each byte's
 * words, which say what it is.
 */
export function findMessages(pages) {
  const found = [];
  for (const page of pages ?? []) {
    const lines = page.lines ?? [];
    for (let i = 0; i < lines.length; i += 1) {
      const raw = tokensOf(lines[i].text);
      const tokens = raw.map(readByteToken);
      const across = messageRun(tokens);
      if (across && (across.run.length >= 5 || !across.open)) {
        // Across a line, perhaps wrapped: the rest from the next lines while they are bytes alone.
        let run = across.run;
        let open = across.open;
        let last = i;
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
          found.push(describe({ page: page.number, line: lines[i].line, lastLine: lines[last].line, tokens: run, labels: null, text: lines.slice(i, last + 1).map((l) => l.text).join(' ') }));
          i = last;
          continue;
        }
      }
      // Down a table: this row's first byte F0, then a byte a row until F7.
      const first = firstByte(raw);
      if (isF0(first?.token)) {
        const run = [first.token];
        const labels = [first.rest];
        let gap = 0;
        let j = i + 1;
        for (; j < lines.length && run.length < 64; j += 1) {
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
          found.push(describe({ page: page.number, line: lines[i].line, lastLine: lines[j].line, tokens: run, labels, text: lines.slice(i, j + 1).map((l) => l.text).join('\n') }));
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
  const read = raw.map(readByteToken);
  if (read.length > 3 && read.every(Boolean)) return null;
  let k = 0;
  let range = false;
  const head = raw.slice(1, 4).map(readByteToken);
  const notation = (w) => /^(?:\$|0x)|[Hh]$|^[01a-z]{8}$/.test(w ?? '');
  if (/^\d+(?:\s*[-–]\s*\d+)?$/.test(raw[0]) && (!readByteToken(raw[0]) || head.some((t, n) => t && notation(raw[n + 1])))) {
    range = /[-–]/.test(raw[0]);
    k = 1;
  } else if (/^[a-z]\)$|^\(\d+\)$|^byte$/i.test(raw[0])) k = 1;
  const cells = raw.slice(k, k + 3).map((w, n) => ({ w, n: k + n, t: readByteToken(w) })).filter((c) => c.t && c.t.kind !== 'more');
  const pick = cells.find((c) => c.t.kind === 'byte' || c.t.kind === 'nibble')
    ?? cells.find((c) => notation(c.w))
    ?? cells[0];
  if (!pick) {
    if (range) return { token: { kind: 'placeholder', name: 'data', text: raw[0], run: true }, rest: raw.slice(1).join(' '), more: true };
    return null;
  }
  if (pick.t.kind === 'checksum' && raw.length > pick.n + 3 && !/sum/i.test(pick.w)) return null;
  // The words around the byte, without its other notation.
  const twin = (n) => n <= pick.n + 1 && cells.some((c) => c.n === n && c.t.kind !== 'checksum');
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
  const example = tokens.every((t) => t.kind === 'byte');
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
  const label = (k) => (labels?.[k] ?? '').toLowerCase();
  const DEVICE = /device|channel|dev\.?\s*(?:id|no)/;
  if (tokens[i]?.kind === 'nibble' || (tokens[i]?.kind === 'placeholder' && /^(?:dev|devid|id|n|nn)$/.test(tokens[i].name)) || DEVICE.test(label(i))) {
    roles[i] = 'deviceId';
    i += 1;
  }
  const fixedStart = i;
  while (i < tokens.length - 1 && tokens[i].kind === 'byte') i += 1;
  const fixed = tokens.slice(fixedStart, i).map((t) => t.value);
  // In an example every byte is given, so where the fixed part ends is not shown; it is matched to a
  // diagram for that (fitChecksum).
  let command = null;
  let modelId = [];
  if (!example && fixed.length) {
    command = fixed.at(-1);
    modelId = fixed.slice(0, -1);
    for (let k = fixedStart; k < i; k += 1) roles[k] = k === i - 1 ? 'command' : 'model';
    // A byte table names them itself: a device ID printed as its default (DEV $00), a byte count, the
    // command by what it does.
    for (let k = fixedStart; k < i; k += 1) {
      if (DEVICE.test(label(k))) roles[k] = 'deviceId';
      else if (/model/.test(label(k))) roles[k] = 'model';
      else if (/byte\s*count|\bsize\b|length/.test(label(k))) roles[k] = 'size';
      else if (/command|function|status|request|data\s*set|parameter\s*change|dump|message\s*id|\bmsg\b|format\s*(?:no|number)/.test(label(k))) roles[k] = 'command';
    }
    modelId = fixed.filter((_, n) => roles[fixedStart + n] === 'model');
    const commands = fixed.filter((_, n) => roles[fixedStart + n] === 'command');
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
      if (/address|offset|parameter\s*(?:group|#|no\b|number)|param(?:eter)?\s*(?:no|#)/.test(label(k))) roles[k] = 'address';
      else if (/size|count|length/.test(label(k))) roles[k] = 'size';
      else if (/data|value/.test(label(k))) roles[k] = 'data';
      else if (/bank/.test(label(k))) roles[k] = 'bank';
      else if (/(?:program|patch|voice|sound|preset|performance)\s*(?:no\b|number|#)/.test(label(k))) roles[k] = 'slot';
      else if (dataFrom >= 0) roles[k] = k < dataFrom ? 'address' : 'data';
      else roles[k] = null;
    }
    if (checksumAt > 0) roles[checksumAt] = 'checksum';
  }
  return {
    page: found.page,
    line: found.line,
    lastLine: found.lastLine,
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
    checksumAt: checksumAt > 0 ? checksumAt : null,
    hasMore: moreAt > 0,
  };
}

/**
 * The address width the manual's diagrams agree on: the placeholders before the data's run, in each
 * diagram that shows a run. A request (RQ1) prints its address and its size as one run of
 * placeholders, so it takes its width from a message that shows a run of data.
 */
export function addressWidth(diagrams) {
  const widths = diagrams.filter((d) => !d.example && d.hasMore).map((d) => d.roles.filter((r) => r === 'address').length).filter((n) => n > 0);
  if (!widths.length) return null;
  const counts = new Map();
  for (const w of widths) counts.set(w, (counts.get(w) ?? 0) + 1);
  return [...counts.entries()].sort((a, b) => b[1] - a[1])[0][0];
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
  diagram.tokens.forEach((t, k) => {
    const role = diagram.roles[k];
    const prev = out.at(-1);
    // A device ID or checksum printed as a value (DEV $00, CHK $7F) is still the part, not that value.
    if (t.kind === 'byte' && role !== 'deviceId' && role !== 'checksum') { out.push(hex2(t.value)); return; }
    const name = role === 'deviceId' ? '$deviceId' : role === 'address' ? '$address' : role === 'data' ? '$encodedValue'
      : role === 'size' ? '$size' : role === 'checksum' ? '$checksum' : role === 'slot' ? '$slot' : role === 'bank' ? '$bank'
      : `$${t.name ?? 'byte'}`;
    // A part runs over several bytes in the diagram and is one variable in the template.
    if (prev !== name || name === '$deviceId') out.push(name);
  });
  return out;
}

const KEYWORDS = [
  ['roland-7bit', /two'?s\s*comp(?:lement|\.)|2'?s\s*comp(?:lement|\.)|128\s*[-–]\s*|subtract(?:ed|ing)?\s+(?:it\s+)?from\s+128|128\s*minus|inverted?\s+and\s+(?:add|plus)/i],
  ['xor-7bit', /exclusive[\s-]*or|\bxor\b|\beor\b/i],
  ['sum-7bit', /lower\s*7\s*bits\s*of\s*(?:the\s*)?sum|sum\s*(?:of[^.]*?)?\s*(?:and|&)\s*(?:0x|\$)?7fh?|modulo\s*128|mod\s*128|least\s*significant\s*7\s*bits/i],
  ['none', /no\s*check\s*sum|without\s*(?:a\s*)?check\s*sum|check\s*sum\s*(?:is\s*)?(?:not\s*used|none)/i],
];

/** Which algorithms the manual's words point at, in the order they are mentioned, with the line. */
export function checksumHints(pages) {
  const hints = [];
  for (const page of pages ?? []) {
    for (const line of page.lines ?? []) {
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
  const starts = [...new Set(['address', 'size', 'slot', 'data'].map((r) => at(r)).filter((k) => k >= 0))].sort((a, b) => a - b);
  return {
    checksum: diagram.checksumAt != null ? diagram.checksumAt + shift : null,
    from: starts[0] ?? null,
    starts,
    to: (diagram.checksumAt != null ? diagram.checksumAt + shift : ex.length - 1) - 1,
  };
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
    for (const start of proven[0].place.starts) {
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
      if (!COMMAND_LINE.test(line.text) || /F0H?\b/.test(line.text)) continue;
      const byte = line.text.match(/\b([0-7][0-9A-F])\s*H\b/) ?? line.text.match(/\b0x([0-7][0-9A-F])\b/i);
      if (!byte) continue;
      const value = parseInt(byte[1], 16);
      if (commands.has(value)) continue;
      const name = line.text.replace(byte[0], ' ').replace(/[()]/g, ' ').replace(/\s+/g, ' ').trim();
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
  return null;
}

/**
 * Everything the manual says about its message format, as candidates: the diagrams (each a template),
 * the address width, the model ID, the commands by name, the printed examples, and the checksum with
 * its proof. Nothing here is confirmed: a message built from it, answered by the synth, does that.
 */
export function readMessageFormat(pages) {
  const messages = findMessages(pages);
  const firstPass = messages.filter((m) => !m.example);
  const width = addressWidth(firstPass);
  const diagrams = firstPass.map((d) => settleRoles(d, width));
  const examples = messages.filter((m) => m.example && m.bytes.length >= 6);
  const hints = checksumHints(pages);
  const commands = readCommands(pages);
  const stated = readModelId(pages);
  const vendor = diagrams.find((d) => d.manufacturer.length && d.manufacturer[0] < 0x7e) ?? null;
  const own = vendor ? diagrams.filter((d) => d.manufacturer.join() === vendor.manufacturer.join()) : diagrams;
  const modelFromDiagrams = own.find((d) => d.modelId.length)?.modelId ?? null;
  const checksum = fitChecksum(own, examples.filter((e) => !vendor || e.bytes.slice(1, 1 + vendor.manufacturer.length).join() === vendor.manufacturer.join()), hints);
  const shapes = own.map((d) => ({
    page: d.page,
    line: d.line,
    text: d.text,
    command: d.command,
    commandName: d.command != null ? commands.get(d.command)?.name ?? null : null,
    template: templateOf(d),
    roles: d.roles,
    request: d.roles.includes('size') || (d.command != null && /request|rq/i.test(commands.get(d.command)?.name ?? '')),
  }));
  return {
    manufacturer: vendor ? { bytes: vendor.manufacturer, name: vendor.manufacturerName } : null,
    deviceId: vendor?.deviceNibble != null ? { nibble: vendor.deviceNibble } : null,
    modelId: stated ?? (modelFromDiagrams ? { bytes: modelFromDiagrams, from: 'diagram' } : null),
    addressBytes: width,
    shapes,
    commands: [...commands.values()],
    examples: examples.map((e) => ({ page: e.page, line: e.line, text: e.text, bytes: e.bytes })),
    checksum,
    hints,
  };
}
