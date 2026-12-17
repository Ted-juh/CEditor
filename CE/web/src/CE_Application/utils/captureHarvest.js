/**
 * What a Capture session learned, written into the profile it was learning.
 *
 * Capture (utils/captureSession.js) ends with a list of learned entries: a controller the synth sent
 * when a control moved, or bytes that moved in one of the profile's dumps. Until this, that list was
 * a report to copy out by hand. `harvestIntoModel` turns each entry into what the profile says about
 * a parameter:
 *
 *   a controller  -> a parameter with a write wire and an rxLive wire, CC or NRPN, its range the
 *                    sweep's when the sweep said one;
 *   dump bytes    -> a parameter, and an entry in that dump's layout at the offset Capture found
 *                    (the dump's data offset: captureDumpSource hands Capture the data without its
 *                    header), with the codec the bytes showed.
 *
 * WHAT IS NOT WRITTEN, and every one of them says why:
 *   - a guess (`candidate`) or a `conflict`. "High confidence writes a parameter. Low confidence
 *     writes a candidate. Nothing writes silence" — and the profile has no place for a candidate,
 *     so it stays in the session until it is captured again or confirmed;
 *   - a shape Capture could not read as one value (several bytes that are not a 14-bit pair or
 *     nibbles, scattered bits, a packed or inconsistent change): the bytes are real, the codec is
 *     not known, and a parameter with a wrong codec writes wrong values to a synth;
 *   - a controller or an offset the profile already gives to ANOTHER parameter. Two parameters on
 *     one controller is a profile that fights itself; the person decides which is right.
 *
 * A MANUAL'S ADDRESS (S4 of the manual importer) is a candidate until a dump says otherwise. Bytes
 * learned at offset N and named as a parameter that has a printed address are the check: the
 * address read as an offset in its block's dump (7 bits a byte, "00 0B" is 11) agrees, and the
 * parameter gets its place in the dump; or it does not, and the synth is believed, the address
 * rewritten to the offset's and both said. `manualAtOffset` is the other half: the names a manual
 * puts at the offset Capture found, offered when the moving byte is named.
 *
 * WHERE A DUMP STARTS. A Roland dump starts at its block's first address, so offset N is address N;
 * a dump that starts further in (one that leaves out a block's name, or one made of the second half
 * of a block) puts every address the same distance off. `dumpStart` is that distance, from what the
 * profile already holds: each field of the dump whose parameter has an address says where offset 0
 * is, and the most of them agreeing is believed. It is asked for addresses of one length: a
 * profile's own are often whole (four bytes, "10 00 00 0B", where offset 0 is the block's address)
 * and a manual's map counts within the block (two, "00 0B"), and the one says nothing of the other. Bytes learned in the session count too, but a
 * distance other than 0 needs two of them saying it: one name off by one is a misprint as likely as
 * a dump that starts elsewhere, and two off by the same amount are not a coincidence.
 *
 * ALREADY THERE is not a conflict. A learned controller or offset that the profile already gives a
 * parameter of the same name is the profile confirmed, and a confirmed entry stamps that parameter
 * verifiedOnHardware. A learned entry whose name the profile has, with no controller or no place in
 * that dump yet, gets the wire or the layout entry added to the parameter that is there.
 *
 * Pure, on a copy: `{ model, results }`, one result per learned entry in session order,
 * `{ index, outcome, scope, id, why }`, outcome one of OUTCOME. Nothing is written twice: an entry
 * marked `written` (markWritten) whose parameter is still in the model is passed over.
 */
import { CONFIDENCE } from './captureInference.js';
import { resolveParams } from '../generated/dpd/resolve.mjs';

export const OUTCOME = {
  added: 'added',
  extended: 'extended',
  confirmed: 'confirmed',
  skipped: 'skipped',
  written: 'written',
};

const hex2 = (n) => n.toString(16).toUpperCase().padStart(2, '0');
const norm = (s) => String(s ?? '').trim().replace(/\s+/g, ' ').toLowerCase();
const slug = (s) => String(s ?? '').toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '') || 'parameter';

/** What a dump said about a manual's printed address. */
export const ADDRESS = { agrees: 'agrees', differs: 'differs' };

const toBytes = (hex) => String(hex ?? '').trim().split(/\s+/).filter(Boolean).map((h) => parseInt(h, 16));

/**
 * A relative address as the offset of its byte in a dump of its block: "00 0B" is 11, "01 05" is
 * 133. Seven bits a byte, the arithmetic of the address maps the manual importer reads (S4), which
 * counts addresses the same way (manualImport addressValue). Null for anything that is not one.
 */
export function addressOffset(hex) {
  const bytes = toBytes(hex);
  if (!bytes.length || bytes.some((b) => !Number.isInteger(b) || b < 0 || b > 0x7F)) return null;
  return bytes.reduce((n, b) => n * 128 + b, 0);
}

/** The other way: an offset as an address of `width` bytes. */
export function offsetAddress(offset, width = 2) {
  const bytes = [];
  let rest = offset;
  for (let i = 0; i < Math.max(1, width); i += 1) { bytes.unshift(rest % 128); rest = Math.floor(rest / 128); }
  return bytes.map(hex2).join(' ');
}

/**
 * Where offset 0 of a dump is, in addresses `width` bytes long: `{ start, from }`, `from` saying what
 * said so ('profile': fields the dump already places; 'session': bytes learned; null: nothing did, and
 * the dump is taken to start at the block's first address). `learned` is the session's learned entries.
 */
export function dumpStart(model, dumpId, learned = [], width = 2) {
  const dump = (model?.dumps ?? []).find((d) => d.id === dumpId);
  if (!dump) return { start: 0, from: null };
  const refs = refIndex(model);
  const tally = (list) => {
    const counts = new Map();
    for (const d of list) counts.set(d, (counts.get(d) ?? 0) + 1);
    // The most agreeing; a tie goes to the block's first address, then to the nearer.
    return [...counts].sort((a, b) => b[1] - a[1] || (a[0] === 0 ? -1 : b[0] === 0 ? 1 : Math.abs(a[0]) - Math.abs(b[0])))[0] ?? null;
  };
  const wide = (hex) => (toBytes(hex).length === width ? addressOffset(hex) : null);
  const placed = (dump.layout ?? []).flatMap((e) => {
    const address = wide(parameterOfRef(model, refs, e.param)?.p.address);
    return address !== null && Number.isInteger(e.offset) ? [address - e.offset] : [];
  });
  const fromProfile = tally(placed);
  if (fromProfile) return { start: fromProfile[0], from: 'profile' };
  const heard = learned.filter((e) => e?.dump === dumpId && Number.isInteger(e.offsets?.[0])).flatMap((e) => {
    const named = namedFor(model, e, null);
    const address = wide(named?.p.address);
    return address !== null ? [address - e.offsets[0]] : [];
  });
  const fromSession = tally(heard);
  if (fromSession && (fromSession[0] === 0 || fromSession[1] >= 2)) return { start: fromSession[0], from: 'session' };
  return { start: 0, from: null };
}

/**
 * The parameters read from a manual whose printed address is this offset: what to suggest naming a
 * dump's moving byte. One per block the address table has, typically, since every block counts from
 * 00 00; the group says which. `dumpId` and `learned` say where the dump starts (dumpStart).
 * `[{ scope, id, name, group, address }]`.
 */
export function manualAtOffset(model, offset, { dumpId = null, learned = [] } = {}) {
  if (!Number.isInteger(offset)) return [];
  const starts = new Map();
  const startFor = (hex) => {
    const width = toBytes(hex).length;
    if (!starts.has(width)) starts.set(width, dumpId ? dumpStart(model, dumpId, learned, width).start : 0);
    return starts.get(width);
  };
  return everyParameter(model)
    .filter(({ p }) => p.provenance?.importedFrom === 'manual' && p.address && addressOffset(p.address) === offset + startFor(p.address))
    .map(({ scope, p }) => ({ scope, id: p.id, name: p.name ?? p.id, group: p.group ?? '', address: p.address }));
}

/**
 * The parameter a learned entry names. A manual repeats names from block to block ("Level" in each
 * tone), so the group is asked first, and then the one whose printed address is where Capture found
 * the bytes; failing both, the first of that name.
 */
function namedFor(model, entry, offset, startFor = () => 0) {
  let found = everyParameter(model).filter(({ p }) => norm(p.name ?? p.id) === norm(entry.label));
  if (found.length > 1 && entry.group) {
    const inGroup = found.filter(({ p }) => norm(p.group) === norm(entry.group));
    if (inGroup.length) found = inGroup;
  }
  if (found.length > 1 && Number.isInteger(offset)) {
    const there = found.filter(({ p }) => p.address && addressOffset(p.address) === offset + startFor(p.address));
    if (there.length) found = there;
  }
  return found[0] ?? null;
}

/** The wire a learned controller is: `{ msg: 'cc', cc }` or `{ msg: 'nrpn', nrpn: 'MSB LSB' }`, or null. */
export function learnedWire(entry, { deviceChannel = 1 } = {}) {
  const number = Number(entry?.controller);
  if (!Number.isInteger(number) || number < 0) return null;
  const channel = wireChannel(entry.channel, deviceChannel);
  const on = channel ? { channel } : {};
  if (entry.kind === 'cc' && number <= 127) return { msg: 'cc', cc: number, ...on };
  if (entry.kind === 'nrpn' && number < 16384) return { msg: 'nrpn', nrpn: `${hex2(Math.floor(number / 128))} ${hex2(number % 128)}`, ...on };
  return null;
}

/**
 * The channel a learned controller's wire names, or null for the device's own. A wire without one
 * is sent on the channel the person gave the synth's device role ($channel), which is right for a
 * controller the synth sent there and would be wrong for one it sent elsewhere (a part on a channel
 * of its own): that one keeps the channel it was heard on. Channels are 1-16, as parsed.
 */
export function wireChannel(channel, deviceChannel = 1) {
  const heard = Number(channel);
  if (!Number.isInteger(heard) || heard < 1 || heard > 16) return null;
  return heard === (Number(deviceChannel) || 1) ? null : heard;
}

const sameWire = (a, b) => a && b && a.msg === b.msg && (a.msg === 'cc' ? a.cc === b.cc : a.nrpn === b.nrpn)
  && String(a.channel ?? '') === String(b.channel ?? '');
const controllerWires = (p) => [...(p?.wires ?? []), ...(p?.rxLive ? [p.rxLive] : [])].filter((w) => w?.msg === 'cc' || w?.msg === 'nrpn');

/**
 * How a dump entry's bytes hold its value, as the profile writes it: the parameter's encoding, the
 * layout entry's codec and size, and the value's natural range. Null when Capture could not say.
 */
export function learnedCodec(entry) {
  const offsets = entry?.offsets ?? [];
  const type = entry?.encoding?.type ?? entry?.kind;
  if (type === 'u7' && offsets.length === 1) return { encoding: { type: 'u7' }, size: 1, range: { min: 0, max: 127 } };
  if (type === 'u8' && offsets.length === 1) return { encoding: { type: 'u8' }, size: 1, range: { min: 0, max: 255 } };
  if ((type === 'u14' || type === 'u14-lsb') && offsets.length === 2) return { encoding: { type }, size: 2, range: { min: 0, max: 16383 } };
  if (type === 'nibbles' && offsets.length >= 2 && offsets.length <= 4) {
    return { encoding: { type: 'nibbles', bytes: offsets.length }, size: offsets.length, range: { min: 0, max: 16 ** offsets.length - 1 } };
  }
  if (type === 'bitslice' && offsets.length === 1) {
    // Capture writes the bits as a mask (captureInference); the profile as a range of bits.
    const mask = entry.encoding?.slices?.[0]?.mask ?? 0;
    const bits = [0, 1, 2, 3, 4, 5, 6, 7].filter((bit) => mask & (1 << bit));
    if (!bits.length) return null;
    const fromBit = bits[0];
    const toBit = bits.at(-1);
    const codec = { type: 'bitslice', slices: [{ byte: 0, fromBit, toBit, valueShift: 0 }] };
    return { encoding: codec, codec, size: 1, range: { min: 0, max: 2 ** (toBit - fromBit + 1) - 1 } };
  }
  return null;
}

/**
 * Every name a dump's layout may use for a parameter, as the dump engine reads them
 * (generated/dpd/dumps.mjs buildParamMap): its resolved id ("tone1.osc.wave"), "scope.id" for its
 * first instance, and the engine's own id. Each to `{ scope, paramId, instance, resolvedId }`.
 */
function refIndex(model) {
  const map = new Map();
  const params = resolveParams(model);
  for (const p of params) {
    if (!map.has(p.resolvedId)) map.set(p.resolvedId, p);
    const alias = `${p.scope}.${p.paramId}`;
    if (p.instance === 0 && !map.has(alias)) map.set(alias, p);
  }
  for (const p of params) {
    const own = p.named ? p.legacyId : p.instance === 0 ? p.paramId : null;
    if (own && !map.has(own)) map.set(own, p);
  }
  return map;
}

/** The parameter a layout reference names, if the model has it: `{ scope, index, p }`. */
function parameterOfRef(model, refs, ref) {
  const hit = refs.get(ref);
  if (!hit) return null;
  const index = (model.scopes?.[hit.scope]?.parameters ?? []).findIndex((p) => p.id === hit.paramId);
  return index < 0 ? null : { scope: hit.scope, index, p: model.scopes[hit.scope].parameters[index], instance: hit.instance };
}

/** The scope, and the instance of it, a dump's layout mostly points into: where its new parameter goes. */
function targetOfDump(refs, dump) {
  const counts = new Map();
  for (const e of dump?.layout ?? []) {
    const hit = refs.get(e.param);
    if (!hit) continue;
    const key = `${hit.scope}\u0000${hit.instance}`;
    counts.set(key, (counts.get(key) ?? 0) + 1);
  }
  const best = [...counts.entries()].sort((a, b) => b[1] - a[1])[0]?.[0];
  if (!best) return null;
  const [scope, instance] = best.split('\u0000');
  return { scope, instance: Number(instance) };
}

/**
 * How many bytes a layout field covers, as the dump engine counts them (dumps.mjs naturalSize): its
 * own size, else its codec's, else its parameter's encoding's. A patch name is twelve bytes by its
 * parameter's text encoding and says so nowhere in the layout.
 */
function fieldWidth(e, param) {
  if (Number.isInteger(e.size) && e.size > 0) return e.size;
  const codec = e.codec ?? param?.encoding ?? { type: 'u7' };
  switch (codec.type) {
    case 'u14': case 'u14-lsb': return 2;
    case 'nibbles': return codec.bytes ?? 2;
    case 'bitslice': return Math.max(0, ...(codec.slices ?? []).map((slice) => slice.byte ?? 0)) + 1;
    case 'text-ascii': return codec.length ?? 1;
    case 'text-nibbled-ascii': return 2 * (codec.length ?? 1);
    default: return 1;
  }
}

/** The scope a controller learned live goes in: the global one, else the first. Made if none. */
function liveScope(model) {
  const scopes = Object.entries(model.scopes ?? {});
  const global = scopes.find(([, s]) => s?.kind === 'global') ?? scopes[0];
  if (global) return global[0];
  model.scopes = { ...(model.scopes ?? {}), global: { kind: 'global', label: 'Parameters', instances: 1, parameters: [] } };
  return 'global';
}

/** Every parameter, with where it is: `{ scope, index, p }`. */
function everyParameter(model) {
  return Object.entries(model.scopes ?? {}).flatMap(([scope, s]) => (s?.parameters ?? []).map((p, index) => ({ scope, index, p })));
}

function provenanceFor(entry, today) {
  const confirmed = entry.confidence === CONFIDENCE.confirmed;
  return {
    source: 'learn',
    verifiedRoundTrip: false,
    verifiedFullDump: false,
    verifiedOnHardware: confirmed ? today : null,
    confirmations: confirmed ? 1 : 0,
    contributors: [],
    importedFrom: null,
  };
}

/** A confirmed entry that agrees with what is there stamps it. */
function stamp(p, entry, today) {
  if (entry.confidence !== CONFIDENCE.confirmed) return;
  p.provenance = {
    ...(p.provenance ?? {}),
    verifiedOnHardware: today,
    confirmations: (p.provenance?.confirmations ?? 0) + 1,
  };
}

function freshId(model, scope, entry) {
  const taken = new Set((model.scopes[scope].parameters ?? []).map((p) => p.id));
  const base = entry.group ? `${slug(entry.group)}.${slug(entry.label || entry.id)}` : slug(entry.label || entry.id);
  let id = base;
  for (let n = 2; taken.has(id); n += 1) id = `${base}-${n}`;
  return id;
}

function valueTypeOf(entry, range) {
  if (entry.signed) return 'signed';
  if (entry.valueType === 'toggle' || (range && range.max - range.min === 1)) return 'toggle';
  // An enum needs its choices named, which Capture cannot do: a stepped control stays a number
  // over its steps until somebody names them on the Parameters screen.
  return 'continuous';
}

function harvestLive(model, entry, today, deviceChannel) {
  const wire = learnedWire(entry, { deviceChannel });
  if (!wire) return { outcome: OUTCOME.skipped, why: `a ${entry.kind} the profile cannot write as a wire` };
  const label = `${wire.msg === 'cc' ? `CC ${wire.cc}` : `NRPN ${wire.nrpn}`}${wire.channel ? ` on channel ${wire.channel}` : ''}`;
  const all = everyParameter(model);
  const onWire = all.find(({ p }) => controllerWires(p).some((w) => sameWire(w, wire)));
  if (onWire) {
    if (norm(onWire.p.name ?? onWire.p.id) === norm(entry.label) || onWire.p.id === entry.id) {
      stamp(onWire.p, entry, today);
      return { outcome: OUTCOME.confirmed, scope: onWire.scope, id: onWire.p.id, why: `${label} is already ${onWire.p.name ?? onWire.p.id}` };
    }
    return { outcome: OUTCOME.skipped, scope: onWire.scope, id: onWire.p.id, why: `${label} is already ${onWire.p.name ?? onWire.p.id} in the profile` };
  }
  const range = entry.range && Number.isFinite(entry.range.min) && Number.isFinite(entry.range.max) && entry.range.max > entry.range.min
    ? { min: entry.range.min, max: entry.range.max } : null;
  const named = namedFor(model, entry, null);
  if (named) {
    if (controllerWires(named.p).length) {
      return { outcome: OUTCOME.skipped, scope: named.scope, id: named.p.id, why: `${named.p.name ?? named.p.id} already has another controller; the synth sent ${label}` };
    }
    named.p.wires = [...(named.p.wires ?? []), { dir: 'write', ...wire }, { dir: 'rxLive', ...wire }];
    named.p.encoding ??= { type: 'u7' };
    named.p.access = { ...(named.p.access ?? {}), write: true };
    stamp(named.p, entry, today);
    return { outcome: OUTCOME.extended, scope: named.scope, id: named.p.id, why: `${label} added to ${named.p.name ?? named.p.id}` };
  }
  const scope = liveScope(model);
  const id = freshId(model, scope, entry);
  const valueType = valueTypeOf(entry, range);
  model.scopes[scope].parameters ??= [];
  model.scopes[scope].parameters.push({
    id,
    name: entry.label,
    ...(entry.group ? { group: entry.group } : {}),
    valueType,
    range: range ?? { min: 0, max: 127 },
    encoding: { type: 'u7' },
    wires: [{ dir: 'write', ...wire }, { dir: 'rxLive', ...wire }],
    access: { read: false, write: true },
    provenance: provenanceFor(entry, today),
    ui: { preferredComponent: valueType === 'toggle' ? 'Toggle' : 'Knob' },
  });
  return { outcome: OUTCOME.added, scope, id, why: `${label}` };
}

function harvestDump(model, entry, today, learned) {
  const dump = (model.dumps ?? []).find((d) => d.id === entry.dump);
  if (!dump) return { outcome: OUTCOME.skipped, why: `the profile has no dump "${entry.dump}" any more` };
  const codec = learnedCodec(entry);
  if (!codec) return { outcome: OUTCOME.skipped, why: `Capture could not read these bytes as one value (${entry.kind}): capture it again` };
  const offset = entry.offsets[0];
  const at = `offset ${offset} of ${dump.name ?? dump.id}`;
  dump.layout ??= [];
  const refs = refIndex(model);
  const span = entry.offsets;
  const clash = dump.layout.find((e) => Number.isInteger(e.offset)
    && span.some((o) => o >= e.offset && o < e.offset + fieldWidth(e, parameterOfRef(model, refs, e.param)?.p)));
  if (clash) {
    const holder = parameterOfRef(model, refs, clash.param);
    const name = holder?.p.name ?? holder?.p.id ?? clash.param;
    if (holder && (norm(name) === norm(entry.label) || holder.p.id === entry.id) && clash.offset === offset) {
      stamp(holder.p, entry, today);
      return { outcome: OUTCOME.confirmed, scope: holder.scope, id: holder.p.id, why: `${at} is already ${name}` };
    }
    return { outcome: OUTCOME.skipped, scope: holder?.scope, id: holder?.p.id, why: `${at} is already ${name} in the profile` };
  }
  // Named as the dump's other fields name theirs: the resolved id of the instance it describes.
  const target = targetOfDump(refs, dump);
  const refOf = (scope, id) => {
    const instance = target?.scope === scope ? target.instance : 0;
    return resolveParams(model).find((p) => p.scope === scope && p.paramId === id && p.instance === instance)?.resolvedId
      ?? `${scope}.${id}`;
  };
  const layoutEntry = (scope, id) => ({
    param: refOf(scope, id),
    offset,
    ...(codec.size > 1 ? { size: codec.size } : {}),
    ...(codec.codec ? { codec: codec.codec } : {}),
  });
  // Where the dump starts, from the fields already there and the session's other bytes.
  const startOf = (hex) => dumpStart(model, dump.id, learned, toBytes(hex).length);
  const named = namedFor(model, entry, offset, (hex) => startOf(hex).start);
  if (named) {
    if (dump.layout.some((e) => parameterOfRef(model, refs, e.param)?.p === named.p)) {
      return { outcome: OUTCOME.skipped, scope: named.scope, id: named.p.id, why: `${named.p.name ?? named.p.id} already has a place in ${dump.name ?? dump.id}; Capture found ${at}` };
    }
    // Where the dump starts, asked before this field is in it: a field always agrees with itself.
    const { start, from } = named.p.address ? startOf(named.p.address) : { start: 0, from: null };
    dump.layout.push(layoutEntry(named.scope, named.p.id));
    named.p.encoding ??= codec.encoding;
    // A manual's address table printed where this parameter is. The dump says where it is.
    const printed = named.p.address ? addressOffset(named.p.address) : null;
    if (printed === null) {
      stamp(named.p, entry, today);
      return { outcome: OUTCOME.extended, scope: named.scope, id: named.p.id, why: `${at} added to ${named.p.name ?? named.p.id}` };
    }
    const startsAt = start && from ? `, the dump starting at address ${offsetAddress(start, toBytes(named.p.address).length)}` : '';
    if (printed === offset + start) {
      stamp(named.p, entry, today);
      return {
        outcome: OUTCOME.extended, scope: named.scope, id: named.p.id, address: ADDRESS.agrees,
        why: `${at} added to ${named.p.name ?? named.p.id}, where the manual's address ${named.p.address} puts it${startsAt}`,
      };
    }
    // The synth is believed, as with a controller: the page can be misread or misprinted, or be for
    // another firmware. The address is rewritten to the one the offset is, in as many bytes.
    const was = named.p.address;
    named.p.address = offsetAddress(offset + start, toBytes(was).length);
    stamp(named.p, entry, today);
    return {
      outcome: OUTCOME.extended, scope: named.scope, id: named.p.id, address: ADDRESS.differs,
      why: `${at} added to ${named.p.name ?? named.p.id}; the manual printed ${was}, the synth puts it at ${named.p.address}${startsAt}, and the synth is believed`,
    };
  }
  const scope = target?.scope ?? liveScope(model);
  const id = freshId(model, scope, entry);
  const valueType = codec.range.max === 1 ? 'toggle' : 'continuous';
  model.scopes[scope].parameters ??= [];
  model.scopes[scope].parameters.push({
    id,
    name: entry.label,
    ...(entry.group ? { group: entry.group } : {}),
    valueType,
    range: codec.range,
    encoding: codec.encoding,
    ...(codec.size > 1 ? { size: codec.size } : {}),
    // Read from the dump. It has no address or wire of its own yet: the message that sets it alone
    // is the device's to show, and a guessed one would write somewhere else.
    access: { read: true, write: false, source: 'bulkDump' },
    provenance: provenanceFor(entry, today),
    ui: { preferredComponent: valueType === 'toggle' ? 'Toggle' : 'Knob' },
  });
  dump.layout.push(layoutEntry(scope, id));
  return { outcome: OUTCOME.added, scope, id, why: at };
}

/**
 * Is what this entry wrote still in `model`? `written` is the session's note of where it went, and
 * the model is the truth: Undo in the Designer takes a written parameter back out, and the entry
 * can then be written again.
 */
export function stillWritten(entry, model, { deviceChannel = 1 } = {}) {
  const at = entry?.written;
  if (!at?.scope || !at?.id) return false;
  if (!model?.scopes?.[at.scope]?.parameters?.some((p) => p.id === at.id)) return false;
  // What was written is the dump's field or the controller, not only the parameter: one added to a
  // parameter already there leaves that parameter behind when it is undone.
  if (entry.dump) {
    const dump = (model.dumps ?? []).find((d) => d.id === entry.dump);
    return !!dump?.layout?.some((e) => e.offset === entry.offsets?.[0]);
  }
  const wire = learnedWire(entry, { deviceChannel });
  return !wire || everyParameter(model).some(({ p }) => controllerWires(p).some((w) => sameWire(w, wire)));
}

/** True for an entry a harvest would try to write into `model`. */
export function harvestable(entry, model, { deviceChannel = 1 } = {}) {
  return !stillWritten(entry, model, { deviceChannel }) && (entry?.confidence === CONFIDENCE.confirmed || entry?.confidence === CONFIDENCE.probable);
}

/**
 * The session's learned entries in a copy of `model`. `{ model, results }`; see the header.
 * `today` is an ISO date, injected so a test is deterministic.
 */
export function harvestIntoModel(model, session, { today = new Date().toISOString().slice(0, 10), deviceChannel = 1 } = {}) {
  const next = JSON.parse(JSON.stringify(model ?? {}));
  next.scopes ??= {};
  const results = (session?.learned ?? []).map((entry, index) => {
    if (stillWritten(entry, next, { deviceChannel })) return { index, outcome: OUTCOME.written, scope: entry.written.scope, id: entry.written.id, why: 'already in the profile' };
    if (entry.confidence === CONFIDENCE.candidate) return { index, outcome: OUTCOME.skipped, why: 'still a guess: capture it again, or confirm it on the synth' };
    if (entry.confidence === CONFIDENCE.conflict) return { index, outcome: OUTCOME.skipped, why: 'in conflict with another parameter: settle it first' };
    if (!harvestable(entry, next, { deviceChannel })) return { index, outcome: OUTCOME.skipped, why: 'not a parameter' };
    const result = entry.dump ? harvestDump(next, entry, today, session.learned)
      : entry.controller != null ? harvestLive(next, entry, today, deviceChannel)
        : { outcome: OUTCOME.skipped, why: 'learned from a dump with no record of which: capture it again' };
    return { index, ...result };
  });
  return { model: next, results };
}

/** The session with each entry a harvest wrote marked, so it is never written twice. */
export function markWritten(session, results, { now = null } = {}) {
  const done = new Map(results
    .filter((r) => r.outcome === OUTCOME.added || r.outcome === OUTCOME.extended || r.outcome === OUTCOME.confirmed)
    .map((r) => [r.index, r]));
  if (!done.size) return session;
  return {
    ...session,
    learned: (session.learned ?? []).map((entry, index) => (done.has(index)
      ? { ...entry, written: { scope: done.get(index).scope, id: done.get(index).id, outcome: done.get(index).outcome, at: now } }
      : entry)),
  };
}

/** "2 added, 1 confirmed, 1 not added" for the button and the line after it. */
export function harvestSummary(results) {
  const count = (o) => results.filter((r) => r.outcome === o).length;
  const parts = [];
  if (count(OUTCOME.added)) parts.push(`${count(OUTCOME.added)} added`);
  if (count(OUTCOME.extended)) parts.push(`${count(OUTCOME.extended)} added to parameters already there`);
  if (count(OUTCOME.confirmed)) parts.push(`${count(OUTCOME.confirmed)} confirmed what the profile had`);
  if (count(OUTCOME.skipped)) parts.push(`${count(OUTCOME.skipped)} not added`);
  return parts.join(', ') || 'nothing to add';
}
