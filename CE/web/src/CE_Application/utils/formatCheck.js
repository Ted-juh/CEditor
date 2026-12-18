/**
 * Checking a profile's message format on the synth itself (step 2 of reading it from the manual).
 *
 * A format read from a manual is a guess until the device answers it. The proof is cheap and clean:
 * build a request from the profile's own shapes, send it, and read what comes back against those
 * shapes. An answer that fits a shape byte for byte, its checksum included, proves at once the
 * manufacturer and model ID, the device byte, the request's shape and the answer's. Whatever else
 * the synth sends while this listens (a parameter change as a knob turns, a dump sent from its own
 * menu) is read the same way, so a synth that answers no request still confirms what it sends.
 *
 * Where a message fits a shape but not its checksum, the checksum is fitted again from the message:
 * each kind the engine computes, from each part of the message to the byte before the checksum. That
 * is the manual's words put right by the device, which is why the manual's words were never trusted.
 *
 * Kept free of stores and the bridge, so a test drives it with a stand-in synth.
 */
import { checksumOf } from '../generated/dpd/codecs.mjs';
import { resolveParams } from '../generated/dpd/resolve.mjs';
import { parseDump } from '../generated/dpd/dumps.mjs';

/** The checksums the engine computes, in the order a fit tries them. */
export const CHECKSUM_TYPES = ['roland-7bit', 'sum-7bit', 'xor'];
/** How long to wait for an answer to one request. */
export const ANSWER_TIMEOUT_MS = 1500;

const hexBytes = (text) => String(text ?? '').trim().split(/\s+/).filter(Boolean).map((h) => parseInt(h, 16)).filter((n) => Number.isFinite(n));
export const hexOf = (bytes) => (bytes ?? []).map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
const tokensOf = (template) => (template ?? []).flatMap((t) => (String(t).startsWith('$') ? [String(t)] : String(t).trim().split(/\s+/)));
/** Parts whose length the shape alone cannot say: an address, a size, the data. */
const LONG = new Set(['$address', '$size', '$encodedValue']);

/**
 * The maker's ID: the profile's, else what its SysEx shapes all begin with after F0 (a profile built
 * from an engine profile writes it into each template): one byte, or three after a 00.
 */
export function makerOf(model) {
  const own = hexBytes(model?.manufacturerId);
  if (own.length) return own;
  const heads = (model?.messageShapes ?? []).filter((s) => s.kind === 'sysex').map((s) => tokensOf(s.template));
  const first = heads[0]?.[1];
  if (!first || first.startsWith('$')) return [];
  const length = parseInt(first, 16) === 0 ? 3 : 1;
  const id = heads[0].slice(1, 1 + length);
  if (id.some((t) => t.startsWith('$')) || !heads.every((h) => id.every((t, k) => h[1 + k] === t))) return [];
  return id.map((t) => parseInt(t, 16));
}

/** How many bytes an address has in this profile: its parameters', else the address given, else 4. */
export function addressWidth(model, address = null) {
  if (address?.length) return address.length;
  const all = [...(model?.parameters ?? []), ...Object.values(model?.scopes ?? {}).flatMap((s) => s?.parameters ?? [])];
  const found = all.find((p) => typeof p?.address === 'string' && p.address.trim());
  return found ? hexBytes(found.address).length : 4;
}

/** The shapes a request can be built from: SysEx shapes that carry no data. */
export function requestShapes(model) {
  return (model?.messageShapes ?? []).filter((s) => s.kind === 'sysex' && !tokensOf(s.template).includes('$encodedValue'));
}

/** What a request shape needs filled in besides the IDs: an address, a size, a slot (or a program in its bank), a bank. */
export function requestNeeds(shape) {
  const t = tokensOf(shape?.template);
  return { address: t.includes('$address'), size: t.includes('$size'), slot: t.includes('$slot') || t.includes('$program'), bank: t.includes('$bank') };
}

/**
 * A shape filled in: `{ bytes, parts }`, each part `{ token, start, length }`, the checksum computed
 * over the range the shape names. `values`: deviceId (a number), address and size (bytes), slot and
 * bank (numbers), data (bytes). Null, with `missing`, when a part has nothing to fill it.
 */
export function buildMessage(shape, model, values = {}) {
  const parts = [];
  const bytes = [];
  for (const token of tokensOf(shape?.template)) {
    let fill;
    if (!token.startsWith('$')) fill = [parseInt(token, 16)];
    else if (token === '$modelId') fill = hexBytes(model?.modelId);
    else if (token === '$manufacturerId') fill = hexBytes(model?.manufacturerId);
    else if (token === '$deviceId') fill = [values.deviceId ?? hexBytes(model?.deviceId)[0] ?? 0x10];
    else if (token === '$address') fill = values.address;
    else if (token === '$size') fill = values.size;
    else if (token === '$encodedValue') fill = values.data;
    else if (token === '$slot' || token === '$program') fill = [values.slot ?? 0];
    else if (token === '$bank') fill = [values.bank ?? 0];
    else if (token === '$checksum') fill = [0];
    // Any other name is one byte the device role sets (a unit ID, a channel): 0 unless given.
    else fill = [values.variables?.[token.slice(1)] ?? 0];
    if (!fill?.length || fill.some((b) => !Number.isInteger(b) || b < 0 || b > 255)) return { bytes: null, missing: token };
    parts.push({ token, start: bytes.length, length: fill.length });
    bytes.push(...fill);
  }
  const at = parts.find((p) => p.token === '$checksum');
  if (at) {
    const range = checksumRange(shape, parts);
    if (!range) return { bytes: null, missing: '$checksum' };
    bytes[at.start] = checksumOf(shape.checksum.type, bytes.slice(range.from, range.to));
  }
  return { bytes, parts };
}

/** The bytes a shape's checksum covers, by its `from` and `to` parts: `{ from, to }`, `to` exclusive. */
function checksumRange(shape, parts) {
  const sum = shape?.checksum;
  if (!sum || sum.type === 'none') return null;
  const at = parts.findIndex((p) => p.token === '$checksum');
  const first = parts.find((p) => p.token === sum.from) ?? parts.slice(0, at).find((p) => p.token !== '$deviceId' && p.token !== '$modelId' && p.token.startsWith('$'));
  const last = [...parts.slice(0, at)].reverse().find((p) => p.token === sum.to) ?? parts[at - 1];
  if (!first || !last || last.start + last.length <= first.start) return null;
  return { from: first.start, to: last.start + last.length };
}

/**
 * The requests to try, one a device ID: the one the profile (or the device role) gives first, then
 * those synths answer to when set to their defaults (7F to all, Roland's 10, 00). Each `{ deviceId,
 * bytes }`; none when a part the request needs is missing.
 */
export function requestTrials(shape, model, values = {}, { deviceId = null } = {}) {
  const own = deviceId ?? hexBytes(model?.deviceId)[0];
  const ids = tokensOf(shape?.template).includes('$deviceId') ? [...new Set([own, 0x7f, 0x10, 0x00].filter((n) => Number.isInteger(n)))] : [null];
  const out = [];
  for (const id of ids) {
    const built = buildMessage(shape, model, { ...values, ...(id != null ? { deviceId: id } : {}) });
    if (built.bytes) out.push({ deviceId: id, bytes: built.bytes });
  }
  return out;
}

/**
 * A message laid over a shape, or null when it does not fit. The parts of a fixed length are read
 * from both ends; what is left between them is the address, the size and the data, split by the
 * address's width. `{ shape, parts, deviceId, fixed }`, `fixed` how many of the shape's own bytes
 * (its literals and the model ID) the message matched: the better fit of two shapes has more.
 */
export function matchShape(shape, model, bytes, { width = 4, loose = false } = {}) {
  const tokens = tokensOf(shape?.template);
  if (shape?.kind !== 'sysex' || !tokens.length || !Array.isArray(bytes)) return null;
  const model_ = hexBytes(model?.modelId);
  const maker = makerOf(model);
  const lengthOf = (t) => (!t.startsWith('$') ? 1 : t === '$modelId' ? model_.length : t === '$manufacturerId' ? maker.length : LONG.has(t) ? null : 1);
  const parts = [];
  // Loose: a literal or the model ID that differs is noted, not refused (`diffs`), so the shape
  // nearest a message the profile cannot read says which byte the manual got wrong. F0, F7 and the
  // maker's own ID must still match: a message that differs there is another maker's.
  const diffs = [];
  let fixed = 0;
  const read = (t, start, index) => {
    const length = lengthOf(t);
    const span = bytes.slice(start, start + length);
    if (span.length !== length) return false;
    const expected = !t.startsWith('$') ? [parseInt(t, 16)] : t === '$modelId' ? model_ : t === '$manufacturerId' ? maker : null;
    if (expected && span.some((b, k) => b !== expected[k])) {
      const framing = start === 0 || start + length === bytes.length || t === '$manufacturerId' || start <= maker.length;
      if (!loose || framing) return false;
      diffs.push({ token: t, index, start, expected, got: span });
    } else if (expected) fixed += length;
    parts.push({ token: t, start, length });
    return true;
  };
  let head = 0;
  let i = 0;
  for (; i < tokens.length && !LONG.has(tokens[i]); i += 1) {
    if (!read(tokens[i], head, i)) return null;
    head += parts.at(-1).length;
  }
  let tail = bytes.length;
  let j = tokens.length - 1;
  const after = [];
  for (; j >= i && !LONG.has(tokens[j]); j -= 1) {
    const length = lengthOf(tokens[j]);
    tail -= length;
    const before = parts.length;
    if (tail < head || !read(tokens[j], tail, j)) return null;
    after.unshift(parts.splice(before)[0]);
  }
  // The long parts in between.
  const middle = tokens.slice(i, j + 1);
  const room = tail - head;
  if (room < 0 || (!middle.length && room)) return null;
  if (middle.length) {
    // A fixed byte between them (Korg's 00 between the address and the value) is one byte, and must match.
    const widths = middle.map((t) => (t === '$encodedValue' ? null : LONG.has(t) ? width : lengthOf(t)));
    const open = widths.filter((w) => w == null).length;
    const known = widths.reduce((n, w) => n + (w ?? 0), 0);
    if (open > 1 || room < known || (!open && room !== known) || (open && room === known)) return null;
    let at = head;
    for (const [k, t] of middle.entries()) {
      const length = widths[k] ?? room - known;
      if (!LONG.has(t)) {
        if (!read(t, at, i + k)) return null;
      } else parts.push({ token: t, start: at, length });
      at += length;
    }
  }
  parts.push(...after);
  parts.sort((p, q) => p.start - q.start);
  const device = parts.find((p) => p.token === '$deviceId');
  return { shape, parts, deviceId: device ? bytes[device.start] : null, fixed, ...(loose ? { diffs } : {}) };
}

/**
 * Whether a matched message's checksum is right: 'ok', 'wrong', or null when its shape has none.
 * Where it is wrong, `fits` lists what does give it, `{ type, from }`, `from` the part it starts at.
 */
export function checkChecksum(match, bytes) {
  const at = match.parts.find((p) => p.token === '$checksum');
  if (!at) return { checksum: null, fits: [] };
  const range = checksumRange(match.shape, match.parts);
  const given = bytes[at.start];
  if (range && checksumOf(match.shape.checksum.type, bytes.slice(range.from, range.to)) === given) return { checksum: 'ok', fits: [] };
  const fits = [];
  const end = at.start;
  for (const type of CHECKSUM_TYPES) {
    for (const part of match.parts) {
      if (part.start >= end || part.token === '$checksum' || !part.token.startsWith('$') || part.token === '$deviceId') continue;
      if (checksumOf(type, bytes.slice(part.start, end)) === given) fits.push({ type, from: part.token });
    }
  }
  return { checksum: 'wrong', fits };
}

/** A matched message's checksum: the byte it carries and the one its shape computes. Null without one. */
export function checksumFor(match, bytes) {
  const at = match?.parts?.find((p) => p.token === '$checksum');
  if (!at) return null;
  const range = checksumRange(match.shape, match.parts);
  return { given: bytes[at.start], computed: range ? checksumOf(match.shape.checksum.type, bytes.slice(range.from, range.to)) : null };
}

/**
 * What a message from the synth is, read against a profile's shapes: the shape it fits best, its
 * device byte, and its checksum. `{ bytes, match: null }` when it fits none, with `manufacturer`
 * when its manufacturer is the profile's (an answer in a shape the profile does not have).
 */
export function readMessage(model, bytes, { width = addressWidth(model) } = {}) {
  if (!Array.isArray(bytes) || bytes[0] !== 0xf0) return { bytes, match: null };
  const matches = (model?.messageShapes ?? []).map((s) => matchShape(s, model, bytes, { width })).filter(Boolean)
    .map((m) => ({ ...m, ...checkChecksum(m, bytes) }))
    // The right checksum first, then the shape the message matched most of.
    .sort((p, q) => (q.checksum !== 'wrong') - (p.checksum !== 'wrong') || q.fixed - p.fixed);
  const best = matches[0];
  // A shape that fits only by its F0, F7 and a device byte says nothing about this message.
  if (!best || best.fixed < 2) {
    const maker = makerOf(model);
    return { bytes, match: null, manufacturer: maker.length > 0 && maker.every((b, k) => bytes[1 + k] === b) };
  }
  return { bytes, match: best };
}

/**
 * The shape nearest a message from the profile's maker that fits none of its shapes: the one it
 * fits with the fewest bytes different, at most two, each a byte of the shape's own (a command
 * byte, the model ID) and none of the maker's ID. `{ match, diffs, checksum, fits }`, each diff
 * `{ token, index, start, expected, got }`; null when no shape comes that near.
 */
export function nearestShape(model, bytes, { width = addressWidth(model) } = {}) {
  if (!Array.isArray(bytes) || bytes[0] !== 0xf0) return null;
  const maker = makerOf(model);
  if (!maker.length || maker.some((b, k) => bytes[1 + k] !== b)) return null;
  const near = (model?.messageShapes ?? []).map((s) => matchShape(s, model, bytes, { width, loose: true }))
    .filter((m) => m && m.diffs.length && m.fixed >= 2)
    .map((m) => ({ ...m, off: m.diffs.reduce((n, d) => n + d.got.filter((b, k) => b !== d.expected[k]).length, 0), ...checkChecksum(m, bytes) }))
    .filter((m) => m.off <= 2 && m.diffs.length <= 2)
    .sort((p, q) => p.off - q.off || (q.checksum !== 'wrong') - (p.checksum !== 'wrong') || q.fixed - p.fixed);
  const best = near[0];
  return best ? { match: best, diffs: best.diffs, checksum: best.checksum, fits: best.fits } : null;
}

/** A template with its `ordinal`th byte (counted as `tokensOf` counts them) put to `value`. */
function replaceToken(template, ordinal, value) {
  let k = 0;
  return template.map((entry) => {
    const text = String(entry);
    if (text.startsWith('$')) { k += 1; return entry; }
    return text.trim().split(/\s+/).map((t) => (k++ === ordinal ? value : t)).join(' ');
  });
}

/**
 * The profile with the bytes a message from the synth corrected: the model ID it carries, or the
 * shape's own byte (a command byte) it differs in. A shape the profile inherits is copied in with
 * the family's others first, since a profile's own shapes replace its family's whole. Each corrected
 * shape notes what the manual had. Returns the next model.
 */
export function fixShape(model, merged, near) {
  const next = JSON.parse(JSON.stringify(model ?? {}));
  const id = near?.match?.shape?.id;
  if (!id) return next;
  const literal = near.diffs.filter((d) => !d.token.startsWith('$'));
  for (const d of near.diffs) if (d.token === '$modelId') next.modelId = hexOf(d.got);
  if (!literal.length) return next;
  if (!(next.messageShapes ?? []).some((s) => s.id === id)) next.messageShapes = JSON.parse(JSON.stringify(merged?.messageShapes ?? []));
  const shape = next.messageShapes.find((s) => s.id === id);
  if (!shape) return next;
  for (const d of literal) shape.template = replaceToken(shape.template, d.index, hexOf(d.got));
  const was = literal.map((d) => `${hexOf(d.expected)} as ${hexOf(d.got)}`).join(', ');
  shape.provenance = { ...(shape.provenance ?? {}), corrected: `The synth sent ${was}.` };
  return next;
}

/**
 * The profile with what a check proved written into it: each own shape that a message from the
 * synth fitted, checksum and all, marked confirmed on the hardware; a checksum the synth corrected,
 * put right on its shape. Shapes the profile inherits are its family's, and are left as they are.
 * `proved`: [{ id, fix? }], `fix` the `{ type, from }` the message fitted. Returns the next model.
 */
export function confirmShapes(model, proved) {
  const next = JSON.parse(JSON.stringify(model ?? {}));
  for (const { id, fix } of proved ?? []) {
    const shape = (next.messageShapes ?? []).find((s) => s.id === id);
    if (!shape) continue;
    if (fix) shape.checksum = { ...shape.checksum, type: fix.type, from: fix.from };
    const p = shape.provenance ?? {};
    shape.provenance = { ...p, verifiedOnHardware: true, confirmations: (p.confirmations ?? 0) + 1 };
  }
  return next;
}

/**
 * Send one request and read the first SysEx that comes back from the device role, trying each
 * device ID in turn until one is answered. Resolves `{ trial, reading }`, or `{ trial: null }` when
 * nothing answered any. `send(hex)` returns false when it could not send; `inbound` is the engine's
 * store of inbound messages, read for `role`'s alone (`fromDevice`).
 */
export function askSynth(trials, { send, inbound, accept = () => true, timeoutMs = ANSWER_TIMEOUT_MS, setTimer = setTimeout, clearTimer = clearTimeout } = {}) {
  return new Promise((resolve) => {
    let k = -1;
    let timer = null;
    let first = true;
    let done = false;
    let unsubscribe = null;
    const finish = (value) => {
      if (done) return;
      done = true;
      if (timer) clearTimer(timer);
      unsubscribe?.();
      resolve(value);
    };
    const next = () => {
      k += 1;
      if (k >= trials.length) { finish({ trial: null }); return; }
      if (send(hexOf(trials[k].bytes)) === false) { finish({ trial: null, unsent: true }); return; }
      if (done) return;
      timer = setTimer(next, timeoutMs);
    };
    unsubscribe = inbound.subscribe((message) => {
      if (first) { first = false; return; }
      if (done || k < 0 || !message?.hex || !accept(message)) return;
      const bytes = String(message.hex).replace(/[^0-9a-f]/gi, '').match(/../g)?.map((h) => parseInt(h, 16)) ?? [];
      if (bytes[0] !== 0xf0) return;
      finish({ trial: trials[k], bytes });
    });
    first = false;
    next();
  });
}

// --- The round trip: a value written with the profile's own change message, then asked back ------
//
// An answer proves the request and the answer's shape; it says nothing of whether the synth takes a
// change written the profile's way. Writing one value, asking for it again and finding it changed
// proves the change message, the parameter's address and its byte together. The value is put back
// as it was found, and only the edit buffer is written: nothing is stored on the synth.

/** How long the synth is given to take a change before it is asked for the value again. */
export const SETTLE_MS = 200;
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

const isChange = (shape) => shape?.kind === 'sysex' && tokensOf(shape.template).includes('$address') && tokensOf(shape.template).includes('$encodedValue');
const isAddressRequest = (shape) => shape?.kind === 'sysex' && !tokensOf(shape.template).includes('$encodedValue')
  && tokensOf(shape.template).includes('$address') && tokensOf(shape.template).includes('$size');

/** The shape a parameter is written with: its write wire's, else the profile's dt1, else its first change shape. */
export function writeShapeFor(merged, param) {
  const shapes = merged?.messageShapes ?? [];
  const wire = param?.wires?.write;
  if (wire?.shape) return shapes.find((s) => s.id === wire.shape && isChange(s)) ?? null;
  if (wire && wire.msg !== 'dt1' && wire.msg !== 'sysex') return null;
  const changes = shapes.filter(isChange);
  return changes.find((s) => s.id === 'dt1') ?? changes[0] ?? null;
}

/** The request a value is asked for with: rq1, else the first that takes an address and a size. */
export function readShapeFor(merged) {
  const requests = (merged?.messageShapes ?? []).filter(isAddressRequest);
  return requests.find((s) => s.id === 'rq1') ?? requests[0] ?? null;
}

/**
 * The parameters a round trip can use: one byte of plain 7-bit value at an address on the device,
 * written and read, the first instance of each. Those read from a manual and not yet confirmed first.
 */
export function roundTripParameters(merged) {
  if (!readShapeFor(merged)) return [];
  const unconfirmed = (p) => p.provenance?.importedFrom === 'manual' && !p.provenance?.verifiedOnHardware;
  // A setting of the synth's own (system, global, setup) is listed after the patch's: it is put back
  // after the trip, but a patch parameter is the one an edit is expected to touch.
  const setting = (p) => { const sc = merged?.scopes?.[p.scope]; return /system|global|setup|common setting/i.test(`${sc?.kind ?? ''} ${p.scope} ${sc?.label ?? ''}`); };
  const own = new Map();
  for (const scope of Object.values(merged?.scopes ?? {})) for (const p of scope?.parameters ?? []) own.set(p.id, p);
  return resolveParams(merged ?? {})
    .filter((p) => p.instance === 0 && p.absAddress && (p.size ?? 1) === 1 && (p.encoding?.type ?? 'u7') === 'u7'
      && p.access?.write !== false && p.access?.read !== false && !p.wiresDeclaredEmpty && writeShapeFor(merged, p))
    .map((p) => ({ ...p, provenance: own.get(p.paramId)?.provenance ?? null }))
    .sort((p, q) => unconfirmed(q) - unconfirmed(p) || setting(p) - setting(q));
}

/**
 * A value one step from `value` that stays inside the parameter's range: up, else down; for a list of
 * choices, the next choice's value, else the one before. Null when there is none.
 */
export function otherValue(value, range, choices = null) {
  const wires = [...new Set((choices ?? []).map((c) => c?.wire).filter((w) => Number.isInteger(w) && w >= 0 && w <= 127))].sort((a, b) => a - b);
  if (wires.length) return wires.find((w) => w > value) ?? [...wires].reverse().find((w) => w < value) ?? null;
  const lo = Math.max(0, Number.isFinite(range?.min) ? range.min : 0);
  const hi = Math.min(127, Number.isFinite(range?.max) ? range.max : 127);
  if (hi <= lo) return null;
  if (value < hi) return Math.max(lo, value + 1);
  return value - 1;
}

/**
 * Write one parameter and read it back. `{ outcome, before, target, after, restored, deviceId,
 * write, read, answer }`, outcome one of:
 *   'written'   - the value read back is the one written: the change message works;
 *   'unchanged' - the synth answered with the value it had: it ignored the change;
 *   'other'     - it answered with neither;
 *   'no-answer' - it answered no request for the value (so nothing was written);
 *   'unreadable'- it answered, but not with this address's value in a shape the profile reads;
 *   'no-change' - the profile has no change message, or the range leaves no other value;
 *   'unsent'    - the port could not send.
 * `send`, `inbound`, `accept`, `timeoutMs` as for askSynth; `pause(ms)` waits for the synth.
 */
export async function roundTrip(merged, param, { send, inbound, accept, deviceId = null, timeoutMs = ANSWER_TIMEOUT_MS, pause = sleep, settleMs = SETTLE_MS, setTimer, clearTimer } = {}) {
  const write = writeShapeFor(merged, param);
  const read = readShapeFor(merged);
  const address = hexBytes(param?.absAddress);
  const base = { write: write?.id ?? null, read: read?.id ?? null };
  if (!write || !read || !address.length) return { ...base, outcome: 'no-change' };
  const width = address.length;
  const size = [...Array(Math.max(0, width - 1)).fill(0), 1];
  const timers = { ...(setTimer ? { setTimer } : {}), ...(clearTimer ? { clearTimer } : {}) };

  const valueOf = async (id) => {
    const trials = requestTrials(read, merged, { address, size }, { deviceId: id });
    const got = await askSynth(id == null ? trials : trials.slice(0, 1), { send, inbound, accept, timeoutMs, ...timers });
    if (got.unsent) return { unsent: true };
    if (!got.trial) return null;
    const m = readMessage(merged, got.bytes, { width }).match;
    const at = m?.parts.find((p) => p.token === '$address');
    const data = m?.parts.find((p) => p.token === '$encodedValue');
    const same = at && hexOf(got.bytes.slice(at.start, at.start + at.length)) === hexOf(address);
    if (!m || m.checksum === 'wrong' || !data || !same) return { unreadable: true, bytes: got.bytes };
    return { value: got.bytes[data.start], deviceId: got.trial.deviceId, answer: m.shape.id };
  };
  const writeValue = (id, value) => {
    const built = buildMessage(write, merged, { deviceId: id ?? undefined, address, data: [value] });
    return built.bytes ? send(hexOf(built.bytes)) !== false : false;
  };

  const first = await valueOf(deviceId);
  if (first?.unsent) return { ...base, outcome: 'unsent' };
  if (!first) return { ...base, outcome: 'no-answer' };
  if (first.unreadable) return { ...base, outcome: 'unreadable', bytes: first.bytes };
  const found = { ...base, before: first.value, deviceId: first.deviceId, answer: first.answer };
  const target = otherValue(first.value, param.range, param.enum);
  if (target == null) return { ...found, outcome: 'no-change' };
  if (!writeValue(first.deviceId, target)) return { ...found, target, outcome: 'unsent' };
  await pause(settleMs);
  const second = await valueOf(first.deviceId);
  // Put it back whatever came of it: the synth may have taken the change and not answered after.
  writeValue(first.deviceId, first.value);
  await pause(settleMs);
  const third = await valueOf(first.deviceId);
  const restored = third?.value === first.value;
  const after = second?.value ?? null;
  const outcome = after == null ? (second?.unreadable ? 'unreadable' : 'no-answer') : after === target ? 'written' : after === first.value ? 'unchanged' : 'other';
  return { ...found, target, after, restored, outcome };
}

/**
 * The profile with a round trip's proof written into it: the parameter's address and byte confirmed
 * on the hardware and by a round trip, and the shapes it went through confirmed as a check confirms
 * them. `param` a resolved parameter (its scope and id); `shapes` the ids of the profile's own shapes.
 */
export function keepRoundTrip(model, param, shapes, today = new Date().toISOString().slice(0, 10)) {
  const next = confirmShapes(model, (shapes ?? []).map((id) => ({ id })));
  const own = next.scopes?.[param?.scope]?.parameters?.find((p) => p.id === param.paramId);
  if (own) own.provenance = { ...(own.provenance ?? {}), verifiedRoundTrip: true, verifiedOnHardware: today };
  return next;
}

// --- A dump's packing proved by the synth ----------------------------------------------------------
//
// A manual that packs eight-bit data in seven-bit bytes gathers seven top bits into an eighth byte, and
// its diagram of that byte is the only word on which way round. A dump from the synth settles it: read
// each way, the right order puts every value inside its parameter's range (a choice among its choices),
// and the wrong one moves the top bits onto other values. A dump with no top bit set reads the same
// either way, and says so: a value above 127, or a negative one, set on the synth tells them apart.

export const PACK_ORDERS = ['msb-low-first', 'msb-high-first'];

/** The parameters of a profile by the ids a dump's layout names them by. */
function paramsByRef(model) {
  const map = new Map();
  let params = [];
  try { params = resolveParams(model ?? {}); } catch { params = []; }
  for (const p of params) {
    map.set(p.resolvedId, p);
    const alias = `${p.scope}.${p.paramId}`;
    if (p.instance === 0 && !map.has(alias)) map.set(alias, p);
  }
  return map;
}

/** Whether a value read from a dump is one its parameter can hold. */
function holds(param, value) {
  if (value === null || value === undefined || Number.isNaN(value)) return false;
  if (typeof value === 'string') return true;
  const range = param?.range;
  if (!range) return true;
  return value >= range.min && value <= range.max;
}

/**
 * Each packed dump of the profile that `bytes` is a message of, read both ways round: `[{ dump,
 * current, orders: [{ order, checked, outside: [{ param, name, value, range }] }], verdict, proved }]`.
 * `verdict`: 'proved' (one order holds every value and the other does not), 'same' (no top bit set,
 * so both read alike), 'both' (each order differs and holds them all), 'neither'.
 */
export function packingProof(model, bytes) {
  const params = paramsByRef(model);
  const out = [];
  for (const dump of model?.dumps ?? []) {
    const pack = dump.message?.payload?.pack;
    if (!pack || pack.type !== 'packed8to7' || !(dump.layout ?? []).length) continue;
    const reads = PACK_ORDERS.map((order) => {
      const as = { ...dump, message: { ...dump.message, payload: { ...dump.message.payload, pack: { ...pack, packOrder: order } } } };
      return { order, parsed: parseDump(as, bytes, model) };
    });
    if (!reads[0].parsed.prefixOk || !reads[0].parsed.suffixOk) continue;
    const orders = reads.map(({ order, parsed }) => {
      const outside = [];
      let checked = 0;
      for (const [ref, value] of Object.entries(parsed.valuesById)) {
        const param = params.get(ref);
        if (!param) continue;
        checked += 1;
        if (!holds(param, value)) outside.push({ param: ref, name: param.name ?? param.paramId, value, range: param.range ?? null });
      }
      return { order, checked, outside, values: parsed.valuesById };
    });
    const same = JSON.stringify(orders[0].values) === JSON.stringify(orders[1].values);
    const good = orders.filter((o) => o.checked > 0 && !o.outside.length);
    const verdict = same ? 'same' : good.length === 1 ? 'proved' : good.length === 2 ? 'both' : 'neither';
    out.push({
      dump: dump.id,
      name: dump.name ?? dump.id,
      current: pack.packOrder ?? 'msb-high-first',
      orders: orders.map(({ values, ...o }) => o),
      verdict,
      proved: verdict === 'proved' ? good[0].order : null,
    });
  }
  return out;
}

/** The profile with a dump's packing set to what the synth proved, and the dump marked confirmed on the hardware. */
export function keepPacking(model, dumpId, order, today = new Date().toISOString().slice(0, 10)) {
  const next = JSON.parse(JSON.stringify(model ?? {}));
  const dump = (next.dumps ?? []).find((d) => d.id === dumpId);
  if (!dump?.message?.payload?.pack) return next;
  dump.message.payload.pack.packOrder = order;
  dump.provenance = { ...(dump.provenance ?? {}), verifiedOnHardware: today };
  return next;
}
