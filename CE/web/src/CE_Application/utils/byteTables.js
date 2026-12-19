// byteTables.js: a scanned manual's message formats, printed a byte a row in binary with what each is
// beside it (Roland's, from 1987 on):
//
//     5.1 Data set (One way)  DT1  12H
//     Byte         Description
//     a  1111 0000   Exclusive status
//     b  0100 0001   Roland ID #
//     c  0000 nnnn   Device-ID # = MIDI basic channel
//     d  0001 0100   Model-ID #  (D-50)
//     e  0001 0010   Command-ID #  (DT1)
//     f  0aaa aaaa   Address MSB
//     ...
//     k  1111 0111   End of System Exclusive
//
// Eight digits of 0 and 1 are the worst thing to read off a picture one at a time, and the words beside
// them are the best. So a row is known by its words, and its byte is checked against everything else the
// page says of it: the status and the end are F0 and F7 by what a SysEx message is, the maker's ID by the
// maker's name, the model ID by the other messages of the manual, which all carry it, and the command by
// its name on the row, its name over the table and its number there. A message whose command fewer than
// two of those agree on, or that lacks a byte its command needs, is left out.

const norm = (s) => String(s ?? '').replace(/[\u2010-\u2015\u2212]/g, '-').replace(/\u00a0/g, ' ').replace(/\s+/g, ' ').trim();

/** Roland's exclusive format, type IV: each command by its short name, and what its message carries. */
const ROLAND = {
  RQ1: { byte: 0x11, name: 'Request data 1', carries: 'size' },
  DT1: { byte: 0x12, name: 'Data set 1', carries: 'data' },
  WSD: { byte: 0x40, name: 'Want to send data', carries: 'size' },
  RQD: { byte: 0x41, name: 'Request data', carries: 'size' },
  DAT: { byte: 0x42, name: 'Data set', carries: 'data' },
  ACK: { byte: 0x43, name: 'Acknowledge', carries: null },
  EOD: { byte: 0x45, name: 'End of data', carries: null },
  ERR: { byte: 0x4e, name: 'Communication error', carries: null },
  RJC: { byte: 0x4f, name: 'Rejection', carries: null },
};

/** What a row is, by its words. The order matters: "Exclusive status" before "End of System Exclusive". */
const ROWS = [
  ['end', /\b\w{2,4}\s*o[fi]\s*sys/i],
  ['start', /\bexclu\w*\s*s\w{3,6}\b/i],
  ['maker', /\bro\w{1,3}nd\b/i],
  ['device', /\bdevi\w{1,2}\b/i],
  ['model', /\bm\w{2}e\w\W{0,3}\s?[1il][d0o]/i],
  ['command', /\bc\w{4,6}d\W{0,3}\s?[1il][d0o]/i],
  ['checksum', /\bcheck\s*sum\b/i],
  ['address', /\ba\w{1,4}res/i],
  ['size', /\bsize/i],
  ['data', /\bd[ao]ta\b/i],
];
const LABELS = { start: 'Exclusive status', maker: 'Manufacturer ID', device: 'Device ID', model: 'Model ID', command: 'Command ID', address: 'Address', size: 'Size', data: 'Data', checksum: 'Checksum', end: 'End of System Exclusive' };

const BIT_ALIKE = { ')': '1', ']': '1', '}': '1', '|': '1', l: '1', I: '1', '!': '1', t: '1', i: '1', O: '0', o: '0', C: '0', Q: '0', D: '0', G: '0', U: '0' };

/** The byte printed in binary before a row's words, or null where it is not eight noughts and ones for certain. */
function bitsBefore(text) {
  const words = text.trim().split(' ');
  for (const t of [words.slice(-2).join(''), words.at(-1) ?? '']) {
    const bits = [...t].map((c) => BIT_ALIKE[c] ?? c).join('');
    // Mostly noughts and ones as read: "Olii" alone is anything.
    if (/^[01]{8}$/.test(bits) && (t.match(/[01]/g) ?? []).length >= 4) return parseInt(bits, 2);
  }
  return null;
}

const HEX_ALIKE = { O: '0', o: '0', Q: '0', I: '1', l: '1', i: '1', '|': '1', '!': '1', S: '5', Z: '2' };

/** The same in hex, as a worked example prints it: "41h", "4lh", "FOh". */
function hexBefore(text) {
  const m = /(?:^|\s)(\S{2})h$/i.exec(text.trim());
  const s = m ? [...m[1]].map((c) => HEX_ALIKE[c] ?? c).join('') : '';
  return /^[0-9A-F]{2}$/.test(s) ? parseInt(s, 16) : null;
}

/** The short name a word is, allowing one letter misread: "DTI", "RIC", "FOD". Null where it could be two. */
function shortName(word) {
  // A 1 at the end is read as the stroke it is: "RQI" is RQ1 and not RQD.
  const w = word.toUpperCase().replace(/^(DT|RQ)[IL!|]$/, '$11');
  if (w.length !== 3) return null;
  if (ROLAND[w]) return w;
  const near = Object.keys(ROLAND).filter((k) => [...k].filter((c, i) => c !== w[i]).length === 1);
  return near.length === 1 ? near[0] : null;
}
const shortNames = (text) => norm(text).split(/[\s(),]+/).map(shortName).filter(Boolean);

const textOf = (line) => norm((line.cells ?? []).length ? line.cells.map((c) => c.text).join(' ') : line.text);

/** What most of a list is, where at least two are and no other is as often; else null. */
function agreed(list) {
  const times = new Map();
  for (const v of list) if (v != null) times.set(v, (times.get(v) ?? 0) + 1);
  const [first, second] = [...times.entries()].sort((a, b) => b[1] - a[1]);
  return first && first[1] >= 2 && first[1] > (second?.[1] ?? 0) ? first[0] : null;
}

/** The tables on one scanned page: each its rows, `{ role, byte, text }`, and the heading over it. */
function tablesOn(page) {
  const lines = page.lines ?? [];
  const found = [];
  const roleOf = (text) => {
    for (const [role, re] of ROWS) {
      const m = re.exec(text);
      if (!m) continue;
      const before = text.slice(0, m.index);
      const inHex = hexBefore(before);
      return { role, byte: inHex ?? bitsBefore(before), hex: inHex != null, after: text.slice(m.index + m[0].length) };
    }
    return null;
  };
  for (let i = 0; i < lines.length; i += 1) {
    const first = roleOf(textOf(lines[i]));
    if (first?.role !== 'start' || textOf(lines[i]).length > 48) continue;
    const rows = [first];
    let j = i + 1;
    for (; j < Math.min(lines.length, i + 26); j += 1) {
      const text = textOf(lines[j]);
      if (/^\W*\w{0,2}\W*w\w?ere\b/i.test(text)) continue;
      const row = roleOf(text);
      if (!row || text.length > 60) continue;
      if (row.role === 'start') break;
      rows.push(row);
      if (row.role === 'end') break;
    }
    if (rows.at(-1).role !== 'end') continue;
    // The heading: the nearest line over the table that names a command.
    let heading = '';
    for (let k = i - 1; k >= Math.max(0, i - 8); k -= 1) {
      const text = textOf(lines[k]);
      if (roleOf(text)?.role === 'end') break;
      if (text.length < 60 && (/\b[0-7][0-9A-F]H\b/.test(text) || shortNames(text).length) && /[a-z]{3,}/.test(text)) { heading = text; break; }
    }
    const boxes = lines.slice(i, j + 1).map((l) => l.bbox).filter(Boolean);
    found.push({
      page: page.number, line: lines[i].line, lastLine: lines[j].line, rows, heading,
      bbox: boxes.length ? [Math.min(...boxes.map((b) => b[0])), Math.min(...boxes.map((b) => b[1])), Math.max(...boxes.map((b) => b[2])), Math.max(...boxes.map((b) => b[3]))] : null,
      text: [heading, ...lines.slice(i, j + 1).map(textOf)].filter(Boolean).join('\n'),
    });
    i = j;
  }
  return found;
}

/**
 * The messages the scanned pages set out in byte tables: `{ messages, examples, taken }`. A message is what
 * the format reader's `describe` takes (manualFormat.js: tokens, labels, page, line), with the command's
 * name; an example is one printed with every byte given, `bytes`, each read; `taken` is where every such table is, also one left out, as `page:line`.
 */
export function byteTables(pages) {
  const tables = (pages ?? []).filter((p) => p.scanned).flatMap(tablesOn);
  const taken = new Set();
  for (const t of tables) for (let l = t.line; l <= t.lastLine; l += 1) taken.add(`${t.page}:${l}`);
  const row = (t, role) => t.rows.find((r) => r.role === role);
  // A worked example ("f  00h  Address MSB", each byte given) is the message as well, and its checksum shows
  // how the manual's checksums are worked out.
  for (const t of tables) t.worked = t.rows.filter((r) => r.hex).length >= 4;
  const whole = tables.filter((t) => ['maker', 'device', 'model', 'command'].every((role) => row(t, role)));
  const model = agreed(whole.map((t) => row(t, 'model').byte));
  if (model == null || model > 0x7f) return { messages: [], examples: [], taken };
  const channel = agreed(whole.map((t) => { const b = row(t, 'device').byte; return b == null ? null : b >> 4; })) ?? 0;
  const count = (t, role) => t.rows.filter((r) => r.role === role).length;
  const width = agreed(whole.filter((t) => count(t, 'address')).map((t) => count(t, 'address')));
  const messages = [];
  const examples = [];
  for (const t of whole) {
    const command = row(t, 'command');
    const printed = /\b([0-7][0-9A-F])H\b/.exec(t.heading);
    const named = [shortNames(command.after)[0], shortNames(t.heading).at(-1)].map((n) => (n ? ROLAND[n].byte : null));
    const byte = agreed([command.byte, printed ? parseInt(printed[1], 16) : null, ...named]);
    if (byte == null) continue;
    const [code, known] = Object.entries(ROLAND).find(([, k]) => k.byte === byte) ?? [];
    if (!known) continue;
    const has = { address: count(t, 'address'), size: count(t, 'size'), data: count(t, 'data'), checksum: count(t, 'checksum') };
    // A row the reading lost leaves a message that is not the one printed.
    const right = known.carries
      ? has.address === width && has.checksum === 1 && (known.carries === 'size' ? has.size === width && !has.data : (t.worked ? has.data >= 1 : has.data === 1) && !has.size)
      : !has.address && !has.size && !has.data && !has.checksum;
    if (!right) continue;
    const tokens = [];
    const labels = [];
    const put = (token, label) => { tokens.push(token); labels.push(label); };
    const part = (role, name, n) => { for (let k = 0; k < n; k += 1) put({ kind: 'placeholder', name, text: name }, LABELS[role]); };
    put({ kind: 'byte', value: 0xf0, text: 'F0' }, LABELS.start);
    put({ kind: 'byte', value: 0x41, text: '41' }, LABELS.maker);
    put({ kind: 'nibble', high: channel << 4, name: 'n', text: `${channel}n` }, LABELS.device);
    put({ kind: 'byte', value: model, text: 'model' }, LABELS.model);
    put({ kind: 'byte', value: byte, text: code }, LABELS.command);
    part('address', 'aa', has.address);
    part('size', 'ss', has.size);
    if (has.data) { part('data', 'dd', 1); put({ kind: 'more', text: ':' }, ''); }
    if (has.checksum) put({ kind: 'checksum', text: 'sum' }, LABELS.checksum);
    put({ kind: 'byte', value: 0xf7, text: 'F7' }, LABELS.end);
    messages.push({ page: t.page, line: t.line, lastLine: t.lastLine, bbox: t.bbox, text: t.text, tokens, labels, commandName: `${known.name} ${code}` });
    if (t.worked && has.checksum) {
      const said = { start: 0xf0, maker: 0x41, model, command: byte, end: 0xf7 };
      const bytes = t.rows.map((r) => said[r.role] ?? r.byte);
      if (bytes.every((b, k) => b != null && (b <= 0x7f || k === 0 || k === bytes.length - 1))) examples.push({ page: t.page, line: t.line, lastLine: t.lastLine, bbox: t.bbox, text: t.text, bytes });
    }
  }
  return { messages, examples, taken };
}
