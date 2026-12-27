import { localCompileDeviceRequest } from '../CE_Application/stores/deviceProfileLocalEngine.js';
import { manufacturerOf, parseHex } from './midiDescribe.js';

export const identityRequest = [0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7];

export function identityReply(message) {
  if (message.length !== 15 && message.length !== 17) return null;
  const bytes = parseHex(message.hex);
  const start = bytes[5] === 0 ? 8 : 6;
  if (bytes.length !== message.length || bytes.length !== start + 9 ||
      bytes[0] !== 0xf0 || bytes[1] !== 0x7e || bytes[3] !== 6 || bytes[4] !== 2 ||
      bytes.at(-1) !== 0xf7 || bytes.slice(1, -1).some(b => b > 127)) return null;
  // Family and model are pairs of 7-bit bytes, least significant first.
  const number = i => bytes[i] + 128 * bytes[i + 1];
  return {
    maker: manufacturerOf([0xf0, ...bytes.slice(5, start)]), device: bytes[2],
    family: number(start), model: number(start + 2), version: bytes.slice(start + 4, -1).join('.'),
  };
}

// A profile can also contain requests for a bank, a numbered program, one part
// or the system settings. Never guess that the first dump is the current patch.
export function currentPatchRequest(profile, replyId) {
  const requests = profile?.requests;
  if (!Array.isArray(requests)) return null;
  const candidates = requests.filter(r => /^(requestCurrent(Program|Patch)(Dump)?|request(Sound)?EditBuffer)$/i.test(r?.id));
  if (candidates.length !== 1) return null;
  const [request] = candidates;
  if (request.kind !== 'sysex' || !Array.isArray(request.template) || request.response?.kind === 'bulkDump') return null;
  const variables = { channel: 1, deviceId: 16, ...profile.variables };
  const usesId = request.template.includes('$deviceId');
  const fromReply = usesId && replyId != null;
  if (fromReply) variables.deviceId = replyId;
  // The general compiler skips unknown tokens. For a live request require all
  // variables to resolve without substitution or clamping.
  for (const token of request.template) {
    if (/^[a-f0-9]{1,2}$/i.test(token)) continue;
    if (!/^\$[a-z0-9_]+$/i.test(token)) return null;
    const value = variables[token.slice(1)];
    if (!Number.isInteger(value) || value < 0 || value > 127) return null;
  }
  const result = localCompileDeviceRequest(profile, { request: request.id, variables });
  if (!result.ok || result.expectedResponseKind !== 'dump' || !result.expectedDumpId || result.continueRequestId) return null;
  const bytes = result.transaction.messages[0].bytes;
  if (bytes.length < 4 || bytes[0] !== 0xf0 || bytes.at(-1) !== 0xf7 || bytes.slice(1, -1).some(b => b > 127)) return null;
  return { bytes, deviceId: usesId ? variables.deviceId : null, fromReply };
}
