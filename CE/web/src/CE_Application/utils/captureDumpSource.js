/**
 * Where the Designer's Capture gets a dump from: the model's own bulk dumps, asked for over the
 * device role's MIDI port and collected off its input.
 *
 * Capture's dump mode diffs one dump against the next (utils/captureSession.js). It never cared
 * where a dump came from, and in the Designer nothing supplied one, so a synth that says nothing
 * when a knob moves could not be learned there at all. This is that supplier, kept free of stores
 * and the bridge so a test can drive it with a fake synth: the screen hands it a send function and
 * the inbound store.
 *
 * WHAT A DUMP IS HERE. The profile already says how the device frames one (`dumps[].message`): the
 * prefix that identifies it, where the data starts, the checksum, how many messages make a whole.
 * The payload handed to Capture is the DATA, unpacked if the device packs it, without the header or
 * the checksum. So an offset Capture learns is an offset in the dump's own `layout`, the number a
 * profile writes down, and a checksum that changes with every edit never reads as a second
 * parameter. A dump spread over several messages is their data end to end.
 *
 * ONLY THE PROFILE'S DUMPS. A dump the model frames (a matcher and a layout) can
 * be told apart from everything else on the port, so nothing else is ever taken for one. A dump
 * with a request is asked for; one without is still usable: the person sends it from the synth's
 * own menu, and this waits for it.
 */
import { buildRequests, buildDumpRequests } from '../generated/dpd/emit-legacy-core.mjs';
import { unpack8to7 } from '../generated/dpd/codecs.mjs';
import { DEFAULT_DEVICE_ROLE } from '../stores/deviceConstants.js';

/**
 * True for an inbound message from the device role `role`, or for any when no role is given. The
 * engine's inbound store carries every mapped device's input (a payload names its `deviceRole`, the
 * default role when it does not), and a capture listens to one synth: a second synth's controller
 * or dump arriving while this one is learned would be learned as this one's.
 */
export function fromDevice(message, role = null) {
  if (!role) return true;
  return String(message?.deviceRole ?? DEFAULT_DEVICE_ROLE) === String(role);
}

/** How long a dump the synth is asked for may take, unless its request says. */
export const ASKED_TIMEOUT_MS = 4000;
/** How long to wait for a dump the person sends from the synth's menu. */
export const SENT_BY_HAND_TIMEOUT_MS = 30000;

const toTokens = (hex) => (hex ? String(hex).trim().split(/\s+/).filter(Boolean) : []);
const isHexByte = (t) => /^[0-9a-f]{1,2}$/i.test(t);

/**
 * The values a `$name` in a template or matcher stands for: the model's device id and variables,
 * channel 1 unless it says otherwise, and the device role's own over both (a synth set to device
 * id 17 answers only to 17). A name nothing defines is 0, as the engine resolves it.
 */
export function dumpVariables(resolved, overrides = {}) {
  const deviceId = resolved?.deviceId != null ? parseInt(toTokens(resolved.deviceId)[0], 16) : undefined;
  return {
    channel: 1,
    ...(Number.isFinite(deviceId) ? { deviceId } : {}),
    ...(resolved?.variables ?? {}),
    ...Object.fromEntries(Object.entries(overrides ?? {}).filter(([, v]) => Number.isFinite(Number(v)))),
  };
}

/**
 * Tokens -> bytes. `$modelId` and `$manufacturerId` are the model's bytes; any other `$name` one
 * byte from `variables`. Null when a token cannot be a byte here: a `$checksum`, `$address` or
 * `$size` left in a template is the engine's to fill from a parameter, and a guessed byte would ask
 * for the wrong thing.
 */
export function tokensToBytes(tokens, resolved, variables) {
  const out = [];
  for (const raw of tokens ?? []) {
    const tok = String(raw ?? '').trim();
    if (tok === '$modelId') { out.push(...toTokens(resolved?.modelId).map((h) => parseInt(h, 16))); continue; }
    if (tok === '$manufacturerId') {
      const id = Array.isArray(resolved?.manufacturerId) ? resolved.manufacturerId : toTokens(resolved?.manufacturerId);
      out.push(...id.map((h) => parseInt(h, 16)));
      continue;
    }
    if (['$checksum', '$address', '$size', '$encodedValue'].includes(tok)) return null;
    if (tok.startsWith('$')) { out.push(Math.max(0, Math.min(127, Math.round(Number(variables?.[tok.slice(1)] ?? 0) || 0)))); continue; }
    if (!isHexByte(tok)) return null;
    out.push(parseInt(tok, 16));
  }
  return out;
}

export const hexOf = (bytes) => bytes.map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');

/** Whatever hex the engine hands over, as bytes. */
export function bytesOfHex(hex) {
  const clean = String(hex ?? '').replace(/[^0-9a-f]/gi, '');
  const out = [];
  for (let i = 0; i + 1 < clean.length; i += 2) out.push(parseInt(clean.slice(i, i + 2), 16));
  return out;
}

/**
 * Every dump of a resolved (inheritance-merged) model that Capture can use, in the model's order.
 *
 * Each: { id, name, prefix, suffix, payload, checksum, messages, request, timeoutMs, retries,
 * askable, why }. `request` is the bytes that ask for it, or null when the synth has to send it by
 * hand (`why` says so, and why).
 */
export function dumpSources(resolved, { variables = {} } = {}) {
  if (!resolved) return [];
  const vars = dumpVariables(resolved, variables);
  // A frame-only dump (a Yamaha bulk header or footer) maps nothing, so nothing in it can move.
  const framed = (resolved.dumps ?? []).filter((d) => d?.message?.matcher && d.layout?.length);
  if (!framed.length) return [];
  const framedIds = new Set(framed.map((d) => d.id));
  const modelBytes = toTokens(resolved.modelId);
  let requests = [];
  try { requests = buildRequests(resolved, modelBytes); } catch { requests = []; }
  try { requests = [...requests, ...buildDumpRequests(resolved, modelBytes, framedIds)]; } catch { /* a shape that cannot be filled: asked for by hand */ }

  const out = [];
  for (const d of framed) {
    const m = d.message;
    const prefix = tokensToBytes(m.matcher.prefix ?? [], resolved, vars);
    const suffix = tokensToBytes(m.matcher.suffix ?? ['F7'], resolved, vars);
    if (!prefix?.length || !suffix) continue;
    const ask = requests.find((r) => r.response?.kind === 'bulkDump' && r.response?.dump === d.id
      && (r.id === d.request || r.id === d.requestShape || !(d.request || d.requestShape)));
    const bytes = ask ? tokensToBytes(ask.template, resolved, vars) : null;
    const request = bytes?.length ? bytes : null;
    const messages = Number.isFinite(m.completion?.messages) && m.completion.messages > 0 ? m.completion.messages : 1;
    out.push({
      id: d.id,
      name: d.name ?? d.id,
      prefix,
      suffix,
      payload: { offset: m.payload?.offset ?? prefix.length, pack: m.payload?.pack ?? null },
      checksum: m.checksum && m.checksum.type !== 'none',
      messages,
      request,
      requestId: ask?.id ?? null,
      timeoutMs: request ? Math.max(ask.timeoutMs ?? ASKED_TIMEOUT_MS, 500) * messages : SENT_BY_HAND_TIMEOUT_MS,
      retries: request ? Math.max(0, Math.min(3, ask.retries ?? 1)) : 0,
      askable: !!request,
      why: request ? ''
        : ask ? `its request needs bytes the engine fills (${ask.template.filter((t) => String(t).startsWith('$')).join(', ')}), so send it from the synth`
          : 'the profile has no request for it, so send it from the synth',
    });
  }
  return out;
}

/** True when `bytes` is one message of `source`'s dump. */
export function matchesDump(source, bytes) {
  if (!Array.isArray(bytes) || bytes.length < source.prefix.length + source.suffix.length) return false;
  if (!source.prefix.every((b, i) => bytes[i] === b)) return false;
  return source.suffix.every((b, i) => bytes[bytes.length - source.suffix.length + i] === b);
}

/** One message's data: after the header, before the checksum and the suffix, unpacked. */
export function messageData(source, bytes) {
  const end = bytes.length - source.suffix.length - (source.checksum ? 1 : 0);
  let data = bytes.slice(source.payload.offset, Math.max(source.payload.offset, end));
  if (source.payload.pack) data = unpack8to7(data, source.payload.pack.packOrder ?? 'msb-high-first', source.payload.pack.groupSize ?? 7);
  return data;
}

/**
 * Collects one dump's messages as they arrive. `take(hex)` says whether a message was the dump's;
 * `done` once all its messages are in; `payload()` their data end to end.
 */
export function dumpCollector(source) {
  const parts = [];
  return {
    take(hex) {
      if (parts.length >= source.messages) return false;
      const bytes = bytesOfHex(hex);
      if (!matchesDump(source, bytes)) return false;
      parts.push(messageData(source, bytes));
      return true;
    },
    get done() { return parts.length >= source.messages; },
    get received() { return parts.length; },
    payload() { return parts.flat(); },
  };
}

/**
 * Ask for one dump and wait for it. Resolves the payload, or null when nothing whole arrived.
 *
 * `send(hex)` puts the request on the wire and returns false when it could not (no app, no port).
 * `inbound` is a store of the engine's midiInputMessage payloads, of which only `role`'s are read
 * (fromDevice). Its current value is skipped: a store replays its last message on subscribing, and
 * that one was answered before anyone asked.
 * A request that times out is sent again up to its retries, starting the collection over, since a
 * half-arrived bank and the start of the next answer must not be glued together.
 */
export function collectDump(source, { send = null, inbound, role = null, setTimer = setTimeout, clearTimer = clearTimeout, log = null } = {}) {
  return new Promise((resolve) => {
    let collector = dumpCollector(source);
    let attempts = 0;
    let timer = null;
    let first = true;
    let finished = false;
    let unsubscribe = null;

    const finish = (value) => {
      if (finished) return;
      finished = true;
      if (timer) clearTimer(timer);
      unsubscribe?.();
      resolve(value);
    };
    const attempt = () => {
      attempts += 1;
      collector = dumpCollector(source);
      if (source.request) {
        const sent = send ? send(hexOf(source.request)) : false;
        if (sent === false) {
          log?.(`[capture] Could not send the request for "${source.name}". Map the synth's MIDI output under its device role.`);
          finish(null);
          return;
        }
      }
      // A synth (or a stand-in) can answer before send returns.
      if (finished) return;
      timer = setTimer(() => {
        if (attempts <= source.retries) attempt();
        else {
          log?.(source.request
            ? `[capture] "${source.name}" did not arrive: ${collector.received} of ${source.messages} message${source.messages === 1 ? '' : 's'} in ${attempts} tr${attempts === 1 ? 'y' : 'ies'}.`
            : `[capture] No "${source.name}" dump arrived. Send it from the synth's own menu while this waits.`);
          finish(null);
        }
      }, source.timeoutMs);
    };

    unsubscribe = inbound.subscribe((message) => {
      if (first) { first = false; return; }
      if (finished || !message?.hex || (message.messageType && message.messageType !== 'sysex') || !fromDevice(message, role)) return;
      if (collector.take(message.hex) && collector.done) finish(collector.payload());
    });
    first = false;
    attempt();
  });
}
