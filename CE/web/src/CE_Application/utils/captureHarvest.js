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

/** The wire a learned controller is: `{ msg: 'cc', cc }` or `{ msg: 'nrpn', nrpn: 'MSB LSB' }`, or null. */
export function learnedWire(entry) {
  const number = Number(entry?.controller);
  if (!Number.isInteger(number) || number < 0) return null;
  if (entry.kind === 'cc' && number <= 127) return { msg: 'cc', cc: number };
  if (entry.kind === 'nrpn' && number < 16384) return { msg: 'nrpn', nrpn: `${hex2(Math.floor(number / 128))} ${hex2(number % 128)}` };
  return null;
}

const sameWire = (a, b) => a && b && a.msg === b.msg && (a.msg === 'cc' ? a.cc === b.cc : a.nrpn === b.nrpn);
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

function harvestLive(model, entry, today) {
  const wire = learnedWire(entry);
  if (!wire) return { outcome: OUTCOME.skipped, why: `a ${entry.kind} the profile cannot write as a wire` };
  const label = wire.msg === 'cc' ? `CC ${wire.cc}` : `NRPN ${wire.nrpn}`;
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
  const named = all.find(({ p }) => norm(p.name ?? p.id) === norm(entry.label));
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

function harvestDump(model, entry, today) {
  const dump = (model.dumps ?? []).find((d) => d.id === entry.dump);
  if (!dump) return { outcome: OUTCOME.skipped, why: `the profile has no dump "${entry.dump}" any more` };
  const codec = learnedCodec(entry);
  if (!codec) return { outcome: OUTCOME.skipped, why: `Capture could not read these bytes as one value (${entry.kind}): capture it again` };
  const offset = entry.offsets[0];
  const at = `offset ${offset} of ${dump.name ?? dump.id}`;
  dump.layout ??= [];
  const refs = refIndex(model);
  const span = entry.offsets;
  const clash = dump.layout.find((e) => Number.isInteger(e.offset) && span.some((o) => o >= e.offset && o < e.offset + (e.size ?? (e.codec?.type === 'u14' || e.codec?.type === 'u14-lsb' ? 2 : 1))));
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
  const named = everyParameter(model).find(({ p }) => norm(p.name ?? p.id) === norm(entry.label));
  if (named) {
    if (dump.layout.some((e) => parameterOfRef(model, refs, e.param)?.p === named.p)) {
      return { outcome: OUTCOME.skipped, scope: named.scope, id: named.p.id, why: `${named.p.name ?? named.p.id} already has a place in ${dump.name ?? dump.id}; Capture found ${at}` };
    }
    dump.layout.push(layoutEntry(named.scope, named.p.id));
    named.p.encoding ??= codec.encoding;
    stamp(named.p, entry, today);
    return { outcome: OUTCOME.extended, scope: named.scope, id: named.p.id, why: `${at} added to ${named.p.name ?? named.p.id}` };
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
export function stillWritten(entry, model) {
  const at = entry?.written;
  if (!at?.scope || !at?.id) return false;
  return !!model?.scopes?.[at.scope]?.parameters?.some((p) => p.id === at.id);
}

/** True for an entry a harvest would try to write into `model`. */
export function harvestable(entry, model) {
  return !stillWritten(entry, model) && (entry?.confidence === CONFIDENCE.confirmed || entry?.confidence === CONFIDENCE.probable);
}

/**
 * The session's learned entries in a copy of `model`. `{ model, results }`; see the header.
 * `today` is an ISO date, injected so a test is deterministic.
 */
export function harvestIntoModel(model, session, { today = new Date().toISOString().slice(0, 10) } = {}) {
  const next = JSON.parse(JSON.stringify(model ?? {}));
  next.scopes ??= {};
  const results = (session?.learned ?? []).map((entry, index) => {
    if (stillWritten(entry, next)) return { index, outcome: OUTCOME.written, scope: entry.written.scope, id: entry.written.id, why: 'already in the profile' };
    if (entry.confidence === CONFIDENCE.candidate) return { index, outcome: OUTCOME.skipped, why: 'still a guess: capture it again, or confirm it on the synth' };
    if (entry.confidence === CONFIDENCE.conflict) return { index, outcome: OUTCOME.skipped, why: 'in conflict with another parameter: settle it first' };
    if (!harvestable(entry, next)) return { index, outcome: OUTCOME.skipped, why: 'not a parameter' };
    const result = entry.dump ? harvestDump(next, entry, today)
      : entry.controller != null ? harvestLive(next, entry, today)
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
