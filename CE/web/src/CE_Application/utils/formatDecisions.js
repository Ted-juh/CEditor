/**
 * Step 3 of reading a manual's message format: each part a manual explains in prose, set out as one
 * decision with its proof. Not an attempt to understand the prose: makers use a handful of schemes,
 * the engine computes each of them, and so each scheme can be tried against what the manual prints
 * (its example messages) and what the synth sends. The manual's words only rank the guesses.
 *
 * A decision is `{ words, options, chosen, evidence, verdict }`: the lines the manual says it in, the
 * short list of answers, the one taken, what each piece of evidence says of it, and the verdict:
 *   'proved'       - every example the manual prints (or the synth sent) gives it;
 *   'contradicted' - an example gives another answer, or none from the list: the closest is shown,
 *                    with the byte that differs;
 *   'words'        - nothing printed to test it by: the manual's words alone;
 *   'unknown'      - no words and nothing to test.
 *
 * Kept free of stores and the screen, so a test reads a manual's format and checks each decision.
 */
import { deviceBytes, shapeChecksum } from './manualFormat.js';
import { checksumFor, hexOf, readMessage } from './formatCheck.js';

const hex2 = (n) => n.toString(16).toUpperCase().padStart(2, '0');
const bytesHex = (bytes) => (bytes ?? []).map(hex2).join(' ');

/** The checksums the engine computes, by the names a profile uses, and what each is in words. */
export const CHECKSUM_KINDS = [
  { type: 'roland-7bit', label: 'Roland: 128 minus the sum, low 7 bits', manual: 'roland-7bit' },
  { type: 'sum-7bit', label: 'The sum, low 7 bits', manual: 'sum-7bit' },
  { type: 'xor', label: 'XOR of the bytes', manual: 'xor-7bit' },
];
const ROLE_ORDER = ['address', 'size', 'slot', 'bank', 'data'];
export const ROLE_WORDS = { address: 'the address', size: 'the size', slot: 'the program', bank: 'the bank', data: 'the data' };

/** The parts a checksum can start at: those that come before it in the manual's messages, in order. */
function checksumStarts(format) {
  const found = new Set();
  for (const shape of format?.shapes ?? []) {
    const at = shape.roles?.indexOf('checksum') ?? -1;
    if (at < 0) continue;
    for (const role of shape.roles.slice(0, at)) if (ROLE_ORDER.includes(role)) found.add(role);
  }
  return ROLE_ORDER.filter((r) => found.has(r));
}

/** The short list: each checksum the engine computes from each part it can start at, and none. */
export function checksumOptions(format) {
  const starts = checksumStarts(format);
  const options = CHECKSUM_KINDS.flatMap((kind) => starts.map((fromRole) => ({ key: `${kind.type}|${fromRole}`, type: kind.type, fromRole, label: `${kind.label}, from ${ROLE_WORDS[fromRole]}` })));
  return [...options, { key: 'none', type: 'none', fromRole: null, label: 'No checksum' }];
}

/** The manual's messages as a profile's shapes, each with `checksum` applied: what Add would write. */
export function shapesWith(format, checksum) {
  const { literal } = deviceBytes(format);
  const model = {
    manufacturerId: format?.manufacturer ? bytesHex(format.manufacturer.bytes) : undefined,
    modelId: format?.modelId?.bytes?.length ? bytesHex(format.modelId.bytes) : undefined,
  };
  model.messageShapes = (format?.shapes ?? []).map((s) => {
    const sum = checksum?.type && checksum.type !== 'none' ? shapeChecksum(s, checksum) : null;
    return { id: s.id, kind: 'sysex', template: s.template.map((t) => (t === '$deviceId' && literal.has(s) ? literal.get(s) : t)), ...(sum ? { checksum: sum } : {}) };
  });
  return model;
}

/** Each printed example read against the shapes with `checksum`: the shape it is, and its checksum's byte against the one computed. */
export function checksumEvidence(format, checksum) {
  const model = shapesWith(format, checksum);
  const width = format?.addressBytes || 4;
  return (format?.examples ?? []).map((e) => {
    const { match } = readMessage(model, e.bytes, { width });
    const sum = match ? checksumFor(match, e.bytes) : null;
    return {
      page: e.page, line: e.line, text: e.text, bytes: e.bytes,
      shape: match?.shape.id ?? null,
      given: sum?.given ?? null,
      computed: sum?.computed ?? null,
      // null: the example is no message the manual explains, or carries no checksum to test.
      ok: !match || !sum || checksum?.type === 'none' ? null : sum.computed === sum.given,
    };
  });
}

/**
 * The checksum as a decision. `choice` is an option's key, or null for the reader's own answer (or,
 * failing that, the option the most examples give). `merged`: the profile, whose shapes the synth has
 * confirmed in Capture count as the synth's word on it.
 */
export function checksumDecision(format, { choice = null, merged = null } = {}) {
  const options = checksumOptions(format).map((o) => {
    const evidence = checksumEvidence(format, o);
    const tested = evidence.filter((e) => e.ok !== null);
    return { ...o, evidence, fits: tested.filter((e) => e.ok).length, of: tested.length };
  });
  const tested = Math.max(0, ...options.map((o) => o.of));
  const read = format?.checksum;
  // Where the reader had only words, the start is the part the same words name (SDATA, the address).
  const named = (read?.proof === 'words' && read.hint?.text) ? startNamed(read.hint.text) : null;
  const own = read?.type ? options.find((o) => o.type === read.type && (o.fromRole === (read.fromRole ?? named ?? null) || o.type === 'none'))
    ?? options.find((o) => o.type === read.type) : null;
  const best = [...options].filter((o) => o.type !== 'none').sort((p, q) => q.fits - p.fits)[0] ?? null;
  const chosen = (choice && options.find((o) => o.key === choice)) || own || (best?.fits ? best : null) || null;
  const words = (format?.hints ?? []).map((h) => ({ page: h.page, line: h.line, text: h.text, points: h.id === 'xor-7bit' ? 'xor' : h.id }));
  const fitAll = options.filter((o) => o.of > 0 && o.fits === o.of && o.type !== 'none');
  // The synth's word: a shape the profile has, confirmed in Capture, built the same way as one of
  // the manual's, with this checksum.
  const synth = chosen ? (merged?.messageShapes ?? []).filter((s) => s.provenance?.verifiedOnHardware && s.checksum
    && shapesWith(format, chosen).messageShapes.some((m) => m.checksum && m.checksum.type === s.checksum.type && m.checksum.from === s.checksum.from && m.template.join(' ') === (s.template ?? []).join(' '))).map((s) => s.id) : [];
  // Every message the manual draws ends without a checksum byte: the drawings are the proof.
  const drawnWithout = read?.proof === 'diagrams' && chosen?.type === 'none';
  let verdict = 'unknown';
  if (drawnWithout) verdict = 'proved';
  else if (chosen?.of && chosen.fits === chosen.of) verdict = 'proved';
  else if (chosen?.of) verdict = 'contradicted';
  else if (synth.length) verdict = 'proved';
  else if (chosen && words.length) verdict = 'words';
  // Where it is contradicted: the answer that comes nearest, and each example it misses by a byte.
  const closest = verdict === 'contradicted' ? [...options].filter((o) => o.of).sort((p, q) => q.fits - p.fits)[0] : null;
  return {
    words,
    options,
    chosen,
    evidence: chosen?.evidence ?? [],
    tested,
    fitAll: fitAll.map((o) => o.key),
    synth,
    drawnWithout,
    verdict,
    closest: closest && closest.key !== chosen?.key ? closest : null,
  };
}

/** The part a line about the checksum names as where it starts: the data, the address, the size. */
function startNamed(text) {
  if (/\b(?:s?data|dd|values?)\b/i.test(text) && !/address/i.test(text)) return 'data';
  if (/address/i.test(text)) return 'address';
  if (/\bsize\b/i.test(text)) return 'size';
  return null;
}

/** The checksum a decision writes, in the reader's own form, for formatToModel and the shape notes. */
export function chosenChecksum(format, decision) {
  const c = decision?.chosen;
  if (!c) return format?.checksum ?? null;
  if (c.type === 'none') return { ...(format?.checksum ?? {}), type: 'none', fromRole: null };
  return { ...(format?.checksum ?? {}), type: c.type, fromRole: c.fromRole, chosen: c.key !== decision.options.find((o) => o.type === format?.checksum?.type && o.fromRole === format?.checksum?.fromRole)?.key };
}

export { bytesHex, hexOf };

// --- Values: what the synth shows, and values over one byte --------------------------------------

/**
 * The values the manual prints the synth showing beside or under the ones it sends, as a decision:
 * rows grouped by how the shown value follows from the one sent (less 64, the same number with a
 * unit, or scaled), each group with its rows. Options: kept as each parameter's display, or not.
 */
export function shownDecision(rows, { choice = 'printed' } = {}) {
  const list = (rows ?? []).filter((r) => r.accepted !== false && r.shown && r.range && !(r.options?.length >= 2));
  const groups = new Map();
  for (const r of list) {
    const same = r.shown.min === r.range.min && r.shown.max === r.range.max;
    const even = r.range.max - r.range.min === r.shown.max - r.shown.min;
    const key = same ? 'unit' : even ? `less ${r.range.min - r.shown.min}` : 'scaled';
    if (!groups.has(key)) groups.set(key, []);
    groups.get(key).push(r);
  }
  const say = (key, r) => (key === 'unit' ? `the number sent, in ${r.shown.unit}`
    : key === 'scaled' ? 'scaled from the number sent' : key === 'less 0' ? 'the number sent' : `the number sent ${key}`);
  // A plus sign only on a range that runs below zero, as manuals print one.
  const fmt = (n, signed) => (signed && n > 0 ? `+${n}` : `${n}`);
  const evidence = [...groups.entries()].sort((a, b) => b[1].length - a[1].length).map(([key, members]) => ({
    key,
    count: members.length,
    says: say(key, members[0]),
    rows: members.slice(0, 3).map((r) => ({ name: r.name, page: r.page, line: r.line, sent: `${r.range.min} - ${r.range.max}`, shown: `${fmt(r.shown.min, r.shown.min < 0)} - ${fmt(r.shown.max, r.shown.min < 0)}${r.shown.unit ? ` ${r.shown.unit}` : ''}` })),
  }));
  return {
    count: list.length,
    options: [
      { key: 'printed', label: 'Show them as the manual prints them' },
      { key: 'sent', label: 'Show the number sent' },
    ],
    chosen: choice === 'sent' ? 'sent' : 'printed',
    evidence,
    // Read from each row's own print: nothing to prove, and nothing guessed.
    verdict: list.length ? 'read' : 'unknown',
  };
}

/**
 * Values over one byte as a decision: those the manual splits four bits a byte (Roland's "#" rows,
 * each line 0000 aaaa) are nibbles, which their bit patterns show; the others it splits another way
 * are read back only unless a split is chosen for those of two bytes.
 */
export function longDecision(rows, { choice = null } = {}) {
  const list = (rows ?? []).filter((r) => r.accepted !== false && r.spread);
  const nibbled = list.filter((r) => r.spread.nibbles);
  const other = list.filter((r) => !r.spread.nibbles);
  const pair = other.filter((r) => r.spread.bytes === 2);
  const sample = (members) => members.slice(0, 3).map((r) => ({ name: r.name, page: r.page, line: r.line, bytes: r.spread.bytes }));
  return {
    count: list.length,
    nibbled: { count: nibbled.length, rows: sample(nibbled) },
    other: { count: other.length, pairs: pair.length, rows: sample(other) },
    options: [
      { key: '', label: 'Read back only' },
      { key: 'u14', label: 'Seven bits a byte, high first' },
      { key: 'u14-lsb', label: 'Seven bits a byte, low first' },
    ],
    chosen: choice ?? '',
    verdict: !list.length ? 'unknown' : other.length ? (choice ? 'chosen' : 'open') : 'read',
  };
}

const PACK_OPTIONS = [
  { key: 'none', label: 'Not packed: seven bits of data a byte' },
  { key: 'msb-low-first', label: 'Seven bytes in eight, the first byte\u2019s top bit lowest' },
  { key: 'msb-high-first', label: 'Seven bytes in eight, the first byte\u2019s top bit highest' },
];

/**
 * The manual's dumps, and how their data is packed, as a decision: which packing (none, or seven
 * eight-bit bytes in eight MIDI bytes, their top bits gathered in the first one way round or the
 * other), and what proves it. The manual's counts ("256 bytes expanded to 293") prove seven in eight
 * or contradict it; the order is read from its diagram of the eighth byte, and only a dump from the
 * synth proves that. `rows`: the review's rows, counted for each dump's table.
 */
export function dumpDecision(format, { choice = null, rows = [] } = {}) {
  const dumps = format?.dumps ?? [];
  const packing = format?.packing ?? { packed: false, words: [], counts: [], diagram: null, order: null };
  const anyPacked = dumps.some((d) => d.packed);
  const read = anyPacked ? (packing.order ?? 'msb-low-first') : 'none';
  const chosen = choice ?? read;
  const fits = packing.counts.filter((c) => c.fits);
  const misfits = packing.counts.filter((c) => !c.fits);
  let verdict;
  if (!dumps.length) verdict = 'unknown';
  else if (chosen === 'none') verdict = fits.length ? 'contradicted' : 'read';
  else if (!fits.length && !packing.diagram) verdict = 'chosen';
  else if (packing.diagram && chosen !== packing.diagram.order) verdict = 'contradicted';
  else verdict = fits.length ? 'proved' : 'read';
  const laid = (d) => (d.table ? (rows ?? []).filter((r) => r.accepted !== false && r.dump?.table === `${d.table.page}:${d.table.line}`).length : 0);
  return {
    count: dumps.length,
    options: anyPacked || packing.words.length ? PACK_OPTIONS : PACK_OPTIONS.slice(0, 1),
    chosen,
    read,
    verdict,
    words: packing.words.slice(0, 4),
    diagram: packing.diagram,
    counts: [...fits, ...misfits.filter((c) => c.unpacked >= 64)].map((c) => ({ ...c, groups: Math.floor(c.unpacked / 7), rest: c.unpacked % 7 })),
    dumps: dumps.map((d) => ({ ...d, laid: laid(d) })),
  };
}

/** The pack order formatToModel takes from a dump decision: undefined left to the manual, null for none. */
export function chosenPacking(decision) {
  if (!decision?.count) return undefined;
  return decision.chosen === 'none' ? null : decision.chosen;
}
