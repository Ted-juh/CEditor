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

/** The checksums the engine computes, in the order a fit tries them. */
export const CHECKSUM_TYPES = ['roland-7bit', 'sum-7bit', 'xor'];
/** How long to wait for an answer to one request. */
export const ANSWER_TIMEOUT_MS = 1500;

const hexBytes = (text) => String(text ?? '').trim().split(/\s+/).filter(Boolean).map((h) => parseInt(h, 16)).filter((n) => Number.isFinite(n));
export const hexOf = (bytes) => (bytes ?? []).map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');
const tokensOf = (template) => (template ?? []).flatMap((t) => (String(t).startsWith('$') ? [String(t)] : String(t).trim().split(/\s+/)));
/** Parts whose length the shape alone cannot say: an address, a size, the data. */
const LONG = new Set(['$address', '$size', '$encodedValue']);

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
export function matchShape(shape, model, bytes, { width = 4 } = {}) {
  const tokens = tokensOf(shape?.template);
  if (shape?.kind !== 'sysex' || !tokens.length || !Array.isArray(bytes)) return null;
  const model_ = hexBytes(model?.modelId);
  const lengthOf = (t) => (!t.startsWith('$') ? 1 : t === '$modelId' ? model_.length : t === '$manufacturerId' ? hexBytes(model?.manufacturerId).length : LONG.has(t) ? null : 1);
  const parts = [];
  let fixed = 0;
  const read = (t, start) => {
    const length = lengthOf(t);
    const span = bytes.slice(start, start + length);
    if (span.length !== length) return false;
    if (!t.startsWith('$') && span[0] !== parseInt(t, 16)) return false;
    if (t === '$modelId' && span.some((b, k) => b !== model_[k])) return false;
    if (t === '$manufacturerId' && span.some((b, k) => b !== hexBytes(model?.manufacturerId)[k])) return false;
    if (!t.startsWith('$') || t === '$modelId' || t === '$manufacturerId') fixed += length;
    parts.push({ token: t, start, length });
    return true;
  };
  let head = 0;
  let i = 0;
  for (; i < tokens.length && !LONG.has(tokens[i]); i += 1) {
    if (!read(tokens[i], head)) return null;
    head += parts.at(-1).length;
  }
  let tail = bytes.length;
  let j = tokens.length - 1;
  const after = [];
  for (; j >= i && !LONG.has(tokens[j]); j -= 1) {
    const length = lengthOf(tokens[j]);
    tail -= length;
    const before = parts.length;
    if (tail < head || !read(tokens[j], tail)) return null;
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
        if (!read(t, at)) return null;
      } else parts.push({ token: t, start: at, length });
      at += length;
    }
  }
  parts.push(...after);
  parts.sort((p, q) => p.start - q.start);
  const device = parts.find((p) => p.token === '$deviceId');
  return { shape, parts, deviceId: device ? bytes[device.start] : null, fixed };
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
    const maker = hexBytes(model?.manufacturerId);
    return { bytes, match: null, manufacturer: maker.length > 0 && maker.every((b, k) => bytes[1 + k] === b) };
  }
  return { bytes, match: best };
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
