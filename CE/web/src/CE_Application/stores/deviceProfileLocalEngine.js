// Local (JUCE-less / draft-source) profile engine: hex parsing, parameter/request/identity
// compilation, dump parsing + collection, preset-scan building and source validation.
// Pure logic, and imports nothing of the editor's: INFOrmant's page uses it to name what a synth
// sends (test/informantPage.test.js holds that). The editor's fallback to a loaded profile's
// source, and the choice of this engine over the C++ one, are in deviceProfileSource.js.
import { DEFAULT_DEVICE_ROLE } from './deviceConstants.js';
// One checksum table, shared with ce.midi.checksum — the two used to be separate implementations
// that already disagreed about which algorithms exist (design doc §48).
import { checksumBytes } from '../utils/checksums.js';

export function bytesToHex(bytes = []) {
  return (bytes ?? [])
    .map((byte) => Number(byte).toString(16).padStart(2, '0').toUpperCase())
    .join(' ');
}

export function clampInt(value, min, max) {
  const number = Math.round(Number(value));
  if (!Number.isFinite(number)) return min;
  return Math.min(max, Math.max(min, number));
}

export function normalizeHex(value = '') {
  return String(value ?? '').trim().toUpperCase().split(/[\s,]+/).filter(Boolean).join(' ');
}

export function parseRawMidiHexText(value = '') {
  const tokens = normalizeHex(value).split(' ').filter(Boolean);
  if (tokens.length === 0) return { ok: false, error: 'Bulk dump hex is required', bytes: [] };

  const bytes = [];
  for (const token of tokens) {
    if (!/^[0-9A-F]{1,2}$/.test(token)) {
      return { ok: false, error: `Invalid MIDI byte: ${token}`, bytes: [] };
    }
    const byte = parseInt(token, 16);
    if (!Number.isFinite(byte) || byte < 0 || byte > 255) {
      return { ok: false, error: `Invalid MIDI byte: ${token}`, bytes: [] };
    }
    bytes.push(byte);
  }

  if (bytes[0] === 0xf0 && bytes.at(-1) !== 0xf7) {
    return { ok: false, error: 'SysEx raw MIDI message must end with F7', bytes: [] };
  }

  return { ok: true, bytes };
}

/** A profile's JSON text, parsed: `{ ok, profile, source }`, or `{ ok: false, error }`. */
export function parseProfileJSON(source = '') {
  const text = String(source ?? '').trim();
  if (!text) return { ok: false, error: 'No profile source loaded.' };
  try {
    const profile = JSON.parse(text);
    if (!profile || typeof profile !== 'object' || Array.isArray(profile)) {
      return { ok: false, error: 'Profile source must be a JSON object.' };
    }
    return { ok: true, profile, source: text };
  } catch (error) {
    return { ok: false, error: error?.message || 'Profile source is not valid JSON.' };
  }
}

function recipeNumber(value, variables = {}, fallback = 0) {
  if (typeof value === 'string' && value.startsWith('$')) {
    const key = value.slice(1);
    return Number(variables[key] ?? fallback);
  }
  return Number(value ?? fallback);
}

/**
 * A value, as the bytes that go on the wire.
 *
 * MIRRORS DeviceProfileEngine.cpp. That is not a nicety here — this engine runs whenever the JUCE
 * bridge is absent or a draft is being edited, so a disagreement means the DPD preview shows a
 * different message from the one the export sends, and someone "fixes" a working profile to match a
 * broken picture of it. The file already carries a comment listing four such divergences in the
 * sysex FRAMING. This is the same class, one level down, in the value ENCODING:
 *
 *   `nibbled` did not exist here at all. Every nibbled parameter fell through to the u7 default and
 *   was emitted as ONE byte where the device expects two, three or four. The GAIA declares 622 of
 *   them — its whole envelope, LFO and filter section — so the fallback engine was building a
 *   short, malformed DT1 for most of the instrument, silently, and the reverse index derived from
 *   it inherited the wrong lengths.
 *
 * The nibble split is C++'s exactly: most significant nibble first, four bits at a time, and a value
 * outside what the nibble count can carry is refused rather than truncated — a silently wrapped
 * parameter is worse than one that does not send.
 */
/** 14-bit encoder names, spelled every way the profiles in this repo spell them. */
const isU14 = (encoding) =>
  encoding === 'u14' || encoding === '14bit' || encoding === 'u14-msb-lsb' || encoding === 'u14-lsb-msb' || encoding === 's14-lsb-msb';

/**
 * How many nibbles this parameter's value occupies, or an error.
 *
 * Absent means two, and 1-8 is a hard bound rather than a clamp — both straight from C++. Not
 * pedantry: clamping an absent count would silently pick ONE nibble where the engine picks two,
 * which is the same shape of quiet disagreement the nibbled encoder exists to end.
 */
function nibbleCount(parameter) {
  const declared = parameter?.encoding?.nibbles;
  const nibbles = declared === undefined || declared === null ? 2 : Math.round(Number(declared));
  if (!Number.isFinite(nibbles) || nibbles <= 0 || nibbles > 8) {
    return { error: `Nibbled encoder requires 1-8 nibbles for ${parameter?.id ?? ''}` };
  }
  return { nibbles };
}

/**
 * How many bytes this parameter's value occupies on the wire.
 *
 * Needed by anything reading MESSAGES rather than building them — the inbound index, which must know
 * where a value ends, and the RQ1 read-back, which has to ask for the right number of bytes. Both
 * previously assumed one, which is right for a u7 and wrong for the 622 nibbled parameters and every
 * 14-bit one.
 */
export function parameterValueWidth(parameter) {
  const encoding = String(parameter?.encoding?.type ?? 'u7');
  if (String(parameter?.type ?? '') === 'text') {
    // A name is as wide as it is long. Returning 1 here said a twelve-character patch name occupied
    // one byte, so an RQ1 read-back asked for one and the inbound index thought the next eleven
    // characters were eleven separate parameters' values.
    const codec = normalizeTextCodec(encoding);
    const length = Math.max(0, Math.round(Number(parameter?.encoding?.length ?? 0)));
    if (codec === 'text-nibbled-ascii') {
      return Math.max(0, Math.round(Number(parameter?.encoding?.nibbles ?? length * 2)));
    }
    return length;
  }
  if (isU14(encoding)) return 2;
  if (encoding === 's21-lsb-msb' || encoding === 's21-msb-lsb' || encoding === 's17-msb-lsb') return 3;
  if (encoding === 'nibbled') return nibbleCount(parameter).nibbles ?? 0;
  return 1;
}

/**
 * A name to wire bytes — the exact inverse of the text branch of `localDecodeDumpParameterValue`,
 * and a mirror of the one in DeviceProfileEngine.cpp.
 *
 * THIS DID NOT EXIST. `encodeParameterValue` had no text branch at all, so a `type: 'text'`
 * parameter fell through to `clampInt(value, 0, 127)`: "GAIA TEST" is not a number, so the result
 * was 0, and the engine reported ok and sent a message one byte long carrying NUL. Every patch-name
 * write in the web runtime — the GAIA, the SH-201, the AN1x — wrote a NUL over the first character
 * of the name instead of the name, and said it had succeeded. The C++ engine has always encoded
 * text correctly, so this was also a straight divergence between the two: the DPD preview showed a
 * message the export would never send.
 */
function encodeTextValue(parameter, value) {
  const encoding = parameter?.encoding ?? {};
  const codec = normalizeTextCodec(String(encoding?.type ?? 'u7'));
  const text = String(value ?? '');
  const length = Math.round(Number(encoding?.length ?? text.length));
  const pad = Number(encoding?.pad ?? 32);
  const id = parameter?.id ?? '';

  if (codec !== 'text-ascii' && codec !== 'text-nibbled-ascii') {
    return { error: `Unsupported text encoder: ${codec} for ${id}` };
  }
  if (!Number.isFinite(length) || length <= 0) {
    return { error: `Text encoder requires a positive length for ${id}` };
  }
  // REFUSED, not truncated. Silently cutting "Bass Monster" to "Bass Monst" would rename the
  // patch on the synth to something the person never typed.
  if (text.length > length) {
    return { error: `Text is longer than ${length} characters for ${id}` };
  }
  if (!Number.isFinite(pad) || pad < 0 || pad > 127) {
    return { error: `Text pad byte outside MIDI data byte range for ${id}` };
  }

  const chars = [];
  for (let index = 0; index < length; index += 1) {
    const byte = index < text.length ? text.charCodeAt(index) : pad;
    if (byte < 32 || byte > 127) return { error: `Text contains non-ASCII/MIDI byte for ${id}` };
    chars.push(byte);
  }

  const bytes = codec === 'text-nibbled-ascii'
    ? chars.flatMap((byte) => [(byte >> 4) & 0x0f, byte & 0x0f])
    : chars;
  return { bytes, number: 0, normalized: Math.min(1, text.length / length), displayed: text };
}

/**
 * The inverse of the encoder: wire bytes back to a value.
 *
 * MIRRORS the dump decoder in DeviceProfileEngine.cpp, which is the only place C++ reads a value out
 * of a message — same encoder names, same nibble order, same 7-bit masking. Returns null when the
 * bytes cannot be a value of this shape, so a caller can ignore a message rather than move a control
 * to a number it invented.
 */
/**
 * `encoding.transform`: what a value is on the wire when the two differ by a formula, as Ctrlr
 * panels' values do ("value + 64", a negative value in two's complement, an inverted range).
 *
 *   wire = trunc(scale × value + offset)          scale 1 and offset 0 unless given
 *   below zero, `negativeScale` / `negativeOffset` instead, when the profile gives either
 *
 * The parameter's range stays in the values a player sees (−8192..8191, say) and the encoding
 * then writes the wire number as it always does: two bytes, nibbles, one byte. MIRRORS
 * DeviceProfileEngine.cpp (transformToWire / transformFromWire); the two must agree byte for byte.
 */
export function transformToWire(transform, value) {
  const number = Number(value);
  if (!transform || typeof transform !== 'object') return number;
  const negative = number < 0 && (transform.negativeScale !== undefined || transform.negativeOffset !== undefined);
  const scale = Number(negative ? (transform.negativeScale ?? transform.scale ?? 1) : (transform.scale ?? 1));
  const offset = Number(negative ? (transform.negativeOffset ?? transform.offset ?? 0) : (transform.offset ?? 0));
  const wire = Math.trunc(scale * number + offset);
  return Number.isFinite(wire) ? wire : NaN;
}

/**
 * The value a wire number stands for: the transform run backwards on whichever branch lands on its
 * own side of zero, inside the parameter's `range` when given, and re-encodes to the same wire
 * number. NaN when none does. The range is what tells two's complement apart: 16383 is +16383 on
 * the positive branch and -1 on the negative one, and only -1 is a value of a -8192..8191 parameter.
 */
export function transformFromWire(transform, wire, range = null) {
  const target = Number(wire);
  const min = Number.isFinite(Number(range?.min)) ? Number(range.min) : -Infinity;
  const max = Number.isFinite(Number(range?.max)) ? Number(range.max) : Infinity;
  if (!transform || typeof transform !== 'object') return target;
  const hasNegative = transform.negativeScale !== undefined || transform.negativeOffset !== undefined;
  const branches = [
    [Number(transform.scale ?? 1), Number(transform.offset ?? 0), (v) => !hasNegative || v >= 0],
    ...(hasNegative
      ? [[Number(transform.negativeScale ?? transform.scale ?? 1), Number(transform.negativeOffset ?? transform.offset ?? 0), (v) => v < 0]]
      : []),
  ];
  for (const [scale, offset, onSide] of branches) {
    if (!scale) continue;
    const guess = Math.round((target - offset) / scale);
    for (const candidate of [guess, guess - 1, guess + 1]) {
      // `+ 0` turns the -0 an inverted range's top reads back as into 0, as the C++ int has it.
      if (onSide(candidate) && candidate >= min && candidate <= max && transformToWire(transform, candidate) === target) return candidate + 0;
    }
  }
  return NaN;
}

/**
 * `encoding.table`: the wire number of each value, from `range.min` up — for values whose wire
 * numbers follow no formula (a Ctrlr list "Off=0, 1=32, 2=65, 3=127", or a formula with branches).
 * Takes precedence over `transform`. MIRRORS DeviceProfileEngine.cpp (wireTableOf).
 */
export function tableToWire(parameter, value) {
  const table = parameter?.encoding?.table;
  const index = Math.round(Number(value)) - Number(parameter?.range?.min ?? 0);
  const wire = Array.isArray(table) ? table[index] : undefined;
  return Number.isInteger(wire) ? wire : NaN;
}

/** The value a wire number stands for under `encoding.table`: the first position holding it. */
export function tableFromWire(parameter, wire) {
  const table = parameter?.encoding?.table;
  const index = Array.isArray(table) ? table.indexOf(Number(wire)) : -1;
  return index >= 0 ? Number(parameter?.range?.min ?? 0) + index : NaN;
}

export function decodeParameterValue(parameter, bytes) {
  const wire = decodeWireValue(parameter, bytes);
  if (Array.isArray(parameter?.encoding?.table) && typeof wire === 'number' && String(parameter?.type ?? '') !== 'text') {
    const value = tableFromWire(parameter, wire);
    return Number.isFinite(value) ? value : null;
  }
  const transform = parameter?.encoding?.transform;
  if (!transform || wire === null || typeof wire !== 'number' || String(parameter?.type ?? '') === 'text') return wire;
  const value = transformFromWire(transform, wire, parameter?.range);
  return Number.isFinite(value) ? value : null;
}

function decodeWireValue(parameter, bytes) {
  const encoding = String(parameter?.encoding?.type ?? 'u7');
  const list = Array.isArray(bytes) ? bytes.map((b) => Number(b)) : [];
  if (list.some((b) => !Number.isFinite(b))) return null;
  if (list.length < parameterValueWidth(parameter)) return null;

  // A name comes back as a name. Falling through to `list[0] & 0x7f` returned the ASCII code of the
  // first letter as the parameter's value, which a caller would then write into a text field.
  if (String(parameter?.type ?? '') === 'text') {
    const decoded = localDecodeDumpParameterValue(parameter, list, 0, null);
    return decoded.ok ? decoded.value : null;
  }

  if (encoding === 'boolean-u7') {
    // The parameter's own wire values first, as the native engine reads them: the SH-201's Tempo
    // Sync is ON at 0 and OFF at 1. Any other byte is read as it always was, non-zero for on.
    const raw = list[0] & 0x7f;
    if (parameter?.trueValue != null && raw === Number(parameter.trueValue)) return 1;
    if (parameter?.falseValue != null && raw === Number(parameter.falseValue)) return 0;
    return raw === 0 ? 0 : 1;
  }
  if (encoding === 'u14' || encoding === '14bit' || encoding === 'u14-msb-lsb') {
    return ((list[0] & 0x7f) << 7) | (list[1] & 0x7f);
  }
  if (encoding === 'u14-lsb-msb') return ((list[1] & 0x7f) << 7) | (list[0] & 0x7f);
  if (encoding === 's14-lsb-msb') {
    const raw = ((list[1] & 0x7f) << 7) | (list[0] & 0x7f);
    return raw >= 8192 ? raw - 16384 : raw;
  }
  if (encoding === 's21-lsb-msb') {
    const raw = ((list[2] & 0x7f) << 14) | ((list[1] & 0x7f) << 7) | (list[0] & 0x7f);
    return raw >= 1048576 ? raw - 2097152 : raw;
  }
  if (encoding === 's21-msb-lsb') {
    const raw = ((list[0] & 0x7f) << 14) | ((list[1] & 0x7f) << 7) | (list[2] & 0x7f);
    return raw >= 1048576 ? raw - 2097152 : raw;
  }
  if (encoding === 's17-msb-lsb') {
    // Bits 14 - 16 are the first byte's low three; its others are not the value's (the A6's mix channel).
    const raw = ((list[0] & 0x07) << 14) | ((list[1] & 0x7f) << 7) | (list[2] & 0x7f);
    return raw >= 65536 ? raw - 131072 : raw;
  }
  if (encoding === 'nibbled') {
    const { nibbles, error } = nibbleCount(parameter);
    if (error) return null;
    let number = 0;
    for (let i = 0; i < nibbles; i++) number = (number << 4) | (list[i] & 0x0f);
    return number;
  }
  if (encoding === 'u8') return list[0] & 0xff;
  if (encoding === 's7') {
    const signedOffset = Number(parameter?.encoding?.signedOffset ?? 64);
    return (list[0] & 0x7f) - (Number.isFinite(signedOffset) ? signedOffset : 64);
  }
  return list[0] & 0x7f;
}

/** The parameter types DeviceProfileEngine.cpp encodes as numbers — its `isIntegerType`. */
const NUMERIC_TYPES = new Set(['integer', 'float', 'bipolar']);

/**
 * A value as a number, read the way `(double) juce::var` reads it — because C++ decides what to
 * refuse from THAT number, and this engine has to decide from the same one.
 *
 * Plain `Number()` disagrees in the cases that reach it: an absent value (a property the bridge
 * dropped) is 0 to JUCE and NaN to Number; so is a word; "12 dB" is 12 to JUCE; "inf" is infinite
 * to JUCE and NaN to Number. Read with Number(), each would be refused here and sent by C++ — the
 * same disagreement as the one this replaces, pointing the other way.
 */
function numberAsJuceReadsIt(value) {
  if (typeof value === 'number') return value;
  if (typeof value === 'boolean') return value ? 1 : 0;
  if (typeof value !== 'string') return 0;              // void, null, an object or a list
  // String::getDoubleValue: leading space, a sign, then "nan", "inf" or the leading number.
  const text = value.trimStart();
  const unsigned = text.replace(/^[+-]/, '');
  if (/^nan/i.test(unsigned)) return NaN;
  if (/^inf/i.test(unsigned)) return text.startsWith('-') ? -Infinity : Infinity;
  const parsed = parseFloat(text);
  return Number.isNaN(parsed) ? 0 : parsed;
}

/** std::round, which takes a half away from zero. Math.round takes -2.5 to -2; C++ to -3. */
const roundAsCpp = (n) => Math.sign(n) * Math.round(Math.abs(n));

/** A bound as `juce::String (double)` writes it: an ostream's default, six significant digits. */
function cppNumberText(n) {
  if (!Number.isFinite(n)) return String(n);
  const [mantissa, power] = n.toExponential(5).split('e');
  const exponent = Number(power);
  const trim = (s) => (s.includes('.') ? s.replace(/\.?0+$/, '') : s);
  if (exponent < -4 || exponent >= 6) {
    return `${trim(mantissa)}e${exponent < 0 ? '-' : '+'}${String(Math.abs(exponent)).padStart(2, '0')}`;
  }
  return trim(n.toFixed(5 - exponent));
}

/**
 * Why a number is refused for this parameter's RANGE, or null — DeviceProfileEngine.cpp's
 * `validateAndEncodeValue`, before it looks at the encoder, and in its words.
 *
 * This engine did not check the range at all. A value outside it went to the encoder, and the u7
 * and 14-bit encoders CLAMPED it to what the bytes could hold, so a bank select declared 0-3 compiled
 * 100 as B0 00 64 and reported ok. C++ refuses that value. The DPD preview therefore showed a
 * message the export would never send — the one disagreement a fallback engine is not allowed.
 *
 * No range means 0-127, and a range missing a bound reads that bound as 0, both as C++ has it. The
 * value is compared unrounded, so 3.4 is outside 0-3 here as it is there.
 */
function rangeRefusal(parameter, number) {
  const id = parameter?.id ?? '';
  if (!Number.isFinite(number)) return `Value is not numeric for ${id}`;
  const range = parameter?.range && typeof parameter.range === 'object' && !Array.isArray(parameter.range)
    ? parameter.range : null;
  const min = range ? numberAsJuceReadsIt(range.min) : 0;
  const max = range ? numberAsJuceReadsIt(range.max) : 127;
  if (number < min || number > max) {
    return `Value outside range ${cppNumberText(min)}-${cppNumberText(max)} for ${id}`;
  }
  return null;
}

/**
 * A value to the bytes that carry it, or `{ error }` — never a value the bytes cannot hold.
 *
 * For a number, in DeviceProfileEngine.cpp's order: not a number, outside the parameter's range
 * (integer, float and bipolar parameters, the types C++ encodes as numbers), then more than the
 * encoder's bytes can hold. Every refusal is C++'s, in C++'s words. Nothing C++ refuses is clamped
 * into a message here: a value the device would not get from the program is not one the preview may
 * show it getting.
 */
export function encodeParameterValue(parameter, value) {
  const transform = parameter?.encoding?.transform;
  const type = String(parameter?.type ?? '');
  // The range is the value's as the player sees it, checked before a table or a transform turns it
  // into the number on the wire, as DeviceProfileEngine.cpp's validateAndEncodeValue checks it.
  if (NUMERIC_TYPES.has(type)) {
    const refused = rangeRefusal(parameter, numberAsJuceReadsIt(value));
    if (refused) return { error: refused };
  }
  if (Array.isArray(parameter?.encoding?.table) && type !== 'text' && type !== 'choice') {
    const wire = tableToWire(parameter, value);
    if (!Number.isFinite(wire)) return { error: `Value ${value} has no entry in the wire table of ${parameter?.id ?? ''}` };
    const encoded = encodeWireValue(parameter, wire);
    return encoded.error ? encoded : { ...encoded, displayed: String(value) };
  }
  if (transform && type !== 'text' && type !== 'choice') {
    // The value as the player sees it, the wire number as the encoder writes it (transformToWire).
    const wire = transformToWire(transform, value);
    if (!Number.isFinite(wire)) return { error: `Value has no wire value for ${parameter?.id ?? ''}` };
    const encoded = encodeWireValue(parameter, wire);
    return encoded.error ? encoded : { ...encoded, displayed: String(value) };
  }
  return encodeWireValue(parameter, value);
}

function encodeNibbles(parameter, number) {
  const { nibbles, error } = nibbleCount(parameter);
  if (error) return { error };
  const max = 16 ** nibbles;
  if (!(number >= 0 && number < max)) {
    return { error: `Nibbled value outside 0-${max - 1} for ${parameter.id ?? ''}` };
  }
  const bytes = [];
  for (let shift = (nibbles - 1) * 4; shift >= 0; shift -= 4) bytes.push((number >> shift) & 0x0f);
  return { bytes, number, normalized: max > 1 ? number / (max - 1) : 0, displayed: String(number) };
}

function encodeWireValue(parameter, value) {
  const encoding = String(parameter?.encoding?.type ?? 'u7');
  const id = parameter?.id ?? '';
  if (String(parameter?.type ?? '') === 'text') return encodeTextValue(parameter, value);
  if (String(parameter?.type ?? '') === 'choice') {
    const choices = Array.isArray(parameter.choices) ? parameter.choices : [];
    // A string is a semantic ID/label first; a number is a wire value.
    // Numeric-looking IDs (GAIA note lengths, for example) must not match an
    // earlier row's wire value before their own row is reached.
    const requested = String(typeof value === 'boolean' ? Number(value) : value);
    const choice = (typeof value === 'string'
      ? choices.find(c => String(c.id) === requested) ?? choices.find(c => String(c.label) === requested)
      : null) ?? choices.find(c => String(c.value) === requested);
    if (!choice) return { error: `Unknown choice value '${requested}' for ${parameter.id ?? ''}` };
    const number = Number(choice.value);
    // A choice with a 14-bit encoding carries 0 - 16383, in two bytes as a 14-bit number does (the
    // Hydrasynth's OSC2 Mode "WaveScan" is 1 * 128 + 1), as DeviceProfileEngine.cpp encodes it.
    const wide = encoding === 'u14' || encoding === '14bit' || encoding === 'u14-msb-lsb' || encoding === 'u14-lsb-msb';
    const nibbled = encoding === 'nibbled';
    if (!Number.isInteger(number) || number < 0 || (!nibbled && number > (wide ? 16383 : 127))) {
      return { error: `Choice encoded value outside MIDI data byte range for ${parameter.id ?? ''}` };
    }
    const encoded = nibbled ? encodeNibbles(parameter, number) : null;
    if (encoded?.error) return encoded;
    const bytes = encoded?.bytes ?? (!wide ? [number] : encoding === 'u14-lsb-msb' ? [number & 0x7f, (number >> 7) & 0x7f] : [(number >> 7) & 0x7f, number & 0x7f]);
    return { bytes, number, semantic: choice.id,
      normalized: choices.length > 1 ? choices.indexOf(choice) / (choices.length - 1) : 1,
      displayed: choice.label || choice.id };
  }
  if (String(parameter?.type ?? '') === 'action') {
    // An action sends its own trigger byte whatever value it is given, as DeviceProfileEngine.cpp's
    // action branch does. It went to the u7 encoder here, so All Notes Off went out as B0 7B 7F for
    // a press where C++ sends B0 7B 00, and a value outside a byte is not one to refuse.
    const number = Number(parameter?.triggerValue ?? parameter?.value ?? 0);
    if (!Number.isInteger(number) || number < 0 || number > 127) {
      return { error: `Action encoded value outside MIDI data byte range for ${id}` };
    }
    return { bytes: [number], number, semantic: true, normalized: 1, displayed: 'Trigger' };
  }
  if (encoding === 'boolean-u7') {
    const on = value === true || ['true', 'on', 'yes', '1'].includes(String(value).toLowerCase());
    // The values the parameter names, as the native engine sends them (falseValue / trueValue):
    // the SH-201's switches are 0 and 1, its Tempo Sync 1 and 0. This sent 127 for every ON, which
    // the SH-201 does not take for a switch. Without them, 0 and 127 as before.
    const number = on ? Number(parameter?.trueValue ?? 127) : Number(parameter?.falseValue ?? 0);
    if (!Number.isInteger(number) || number < 0 || number > 127) return { error: `Boolean wire value outside MIDI data byte range for ${parameter?.id ?? ''}` };
    return { bytes: [number], number, normalized: on ? 1 : 0, displayed: on ? 'On' : 'Off' };
  }
  const numeric = numberAsJuceReadsIt(value);
  // Rounded once, as C++ does, and compared as a whole: NaN is in no byte's range, so a type that is
  // not range-checked still cannot send one.
  const rounded = roundAsCpp(numeric);

  // isU14 counts s14-lsb-msb among the two-byte encodings (its width); it is signed, and has its
  // own branch below.
  if (isU14(encoding) && encoding !== 's14-lsb-msb') {
    if (!(rounded >= 0 && rounded <= 16383)) return { error: `Encoded u14 value outside 0-16383 for ${id}` };
    const [msb, lsb] = [(rounded >> 7) & 0x7f, rounded & 0x7f];
    // u14-lsb-msb keeps the same 14 bits least significant byte first, as decodeParameterValue reads
    // them. It used to fall through to the u7 line and go out as one byte.
    const bytes = encoding === 'u14-lsb-msb' ? [lsb, msb] : [msb, lsb];
    return { bytes, number: rounded, normalized: rounded / 16383, displayed: String(rounded) };
  }
  if (encoding === 's21-lsb-msb') {
    // Signed over 21 bits, three bytes least significant first, as DeviceProfileEngine.cpp encodes it
    // (the KingKORG's parameter change).
    const number = Math.round(Number(value) || 0);
    if (number < -1048576 || number > 1048575) return { error: `Encoded s21 value outside -1048576-1048575 for ${parameter?.id ?? ''}` };
    const wire = number & 0x1fffff;
    return { bytes: [wire & 0x7f, (wire >> 7) & 0x7f, (wire >> 14) & 0x7f], number, normalized: (number + 1048576) / 2097151, displayed: String(number) };
  }
  if (encoding === 's21-msb-lsb') {
    // The same 21 bits, most significant byte first, as DeviceProfileEngine.cpp encodes it (the
    // KRONOS's parameter change: `valueH 0scccccc, valueM, valueL`, 21-bit two's complement).
    const number = Math.round(Number(value) || 0);
    if (number < -1048576 || number > 1048575) return { error: `Encoded s21 value outside -1048576-1048575 for ${parameter?.id ?? ''}` };
    const wire = number & 0x1fffff;
    return { bytes: [(wire >> 14) & 0x7f, (wire >> 7) & 0x7f, wire & 0x7f], number, normalized: (number + 1048576) / 2097151, displayed: String(number) };
  }
  if (encoding === 's17-msb-lsb') {
    // Signed over 17 bits, three bytes most significant first, the first carrying bits 14 - 16 only, as
    // DeviceProfileEngine.cpp encodes it (the Alesis A6's MIDI Editing: <data2> is 0xxx xyyy, xxxx the
    // mix channel and yyy bits 14 - 16; sent with the mix channel 0).
    const number = Math.round(Number(value) || 0);
    if (number < -65536 || number > 65535) return { error: `Encoded s17 value outside -65536-65535 for ${parameter?.id ?? ''}` };
    const wire = number & 0x1ffff;
    return { bytes: [(wire >> 14) & 0x07, (wire >> 7) & 0x7f, wire & 0x7f], number, normalized: (number + 65536) / 131071, displayed: String(number) };
  }
  if (encoding === 's14-lsb-msb') {
    // Signed, two's complement over 14 bits, least significant byte first, as DeviceProfileEngine.cpp
    // encodes it (Korg's parameter change: -50 goes out 4E 7F).
    const number = Math.round(Number(value) || 0);
    if (number < -8192 || number > 8191) return { error: `Encoded s14 value outside -8192-8191 for ${parameter?.id ?? ''}` };
    const wire = number & 0x3fff;
    return { bytes: [wire & 0x7f, (wire >> 7) & 0x7f], number, normalized: (number + 8192) / 16383, displayed: String(number) };
  }
  if (encoding === 'nibbled') return encodeNibbles(parameter, rounded);
  if (encoding === 's7') {
    // Signed 7-bit: the value plus its bias (64 unless the profile says otherwise), the reverse of
    // decodeParameterValue's s7 branch, and what DeviceProfileEngine.cpp and the DPD's codecs.mjs
    // write. It fell through to the u7 line below, which clamped the signed value to 0-127: every
    // negative value went out as 0, the bottom of the range, and every other one 64 too low, so a
    // pan of 0 read back as -64. A value the byte cannot hold is refused, as a nibbled one is.
    const offset = Number(parameter?.encoding?.signedOffset ?? 64);
    const bias = Number.isFinite(offset) ? offset : 64;
    const signed = rounded;
    const byte = signed + bias;
    if (!(byte >= 0 && byte <= 127)) {
      return { error: `Encoded s7 value outside MIDI data byte range for ${id}` };
    }
    return { bytes: [byte], number: byte, normalized: byte / 127, displayed: String(signed) };
  }
  if (['boolean', 'momentary'].includes(String(parameter?.type ?? ''))) {
    // A switch C++ reads as on or off (its boolean branch), and never refuses for its value. Without
    // a boolean-u7 encoder this engine writes one as a byte instead: a separate difference from C++,
    // left exactly as it was rather than made into a refusal C++ does not make.
    const number = clampInt(value, 0, 127);
    return { bytes: [number], number, normalized: number / 127, displayed: String(number) };
  }
  // u7, and the fallback for an encoder name this engine does not know. This line CLAMPED to 0-127,
  // which is how a value outside its parameter's range came out as a plausible message.
  if (!(rounded >= 0 && rounded <= 127)) {
    return { error: `Encoded u7 value outside MIDI data byte range for ${id}` };
  }
  return { bytes: [rounded], number: rounded, normalized: rounded / 127, displayed: String(rounded) };
}

// Scope the lookups to one indexing pass. A profile can have thousands of
// parameters and recipes, and each fingerprint needs several compilations.
export function createParameterCompiler(profile) {
  const byId = items => {
    const map = new Map();
    for (const item of items ?? []) {
      const id = String(item?.id ?? '');
      if (!map.has(id)) map.set(id, item);
    }
    return map;
  };
  const lookup = { parameters: byId(profile.parameters), recipes: byId(profile.messageRecipes) };
  return request => localCompileParameter(profile, request, lookup);
}

export function localCompileParameter(profile, request = {}, lookup = null) {
  const parameterId = String(request.parameterId ?? '');
  const parameter = lookup ? lookup.parameters.get(parameterId)
    : (profile.parameters ?? []).find((item) => String(item?.id ?? '') === parameterId);
  if (!parameter) return { ok: false, error: `Parameter "${parameterId}" is not in this profile.` };

  const recipeId = String(parameter.messageRecipe ?? '');
  const recipe = lookup ? lookup.recipes.get(recipeId)
    : (profile.messageRecipes ?? []).find((item) => String(item?.id ?? '') === recipeId);
  if (!recipe) return { ok: false, error: `Recipe "${recipeId}" was not found for ${parameterId}.` };

  const variables = { channel: 1, deviceId: 16, ...(profile.variables ?? {}), ...(request.variables ?? {}) };
  const encoded = encodeParameterValue(parameter, request.value);
  if (encoded.error) return { ok: false, error: encoded.error };
  const channel = clampInt(recipeNumber(recipe.channel, variables, variables.channel ?? 1), 1, 16);
  const status = 0xb0 + channel - 1;
  const kind = String(recipe.kind ?? 'cc');
  let bytes = [];

  if (kind === 'cc') {
    const controller = clampInt(recipe.controller, 0, 127);
    if (recipe.lsbController === undefined) {
      bytes = [status, controller, encoded.bytes[0] ?? 0];
    } else {
      // A 14-bit pair, as DeviceProfileEngine.cpp sends it: the MSB on `controller`, then the LSB on
      // `lsbController` (MIDI's coarse and fine, usually n and n + 32). The MSB goes first because a
      // receiver resets the fine half when the coarse one arrives. One byte (a value below 128 with a
      // 7-bit encoder) is the coarse half alone, its fine half 0.
      const lsbController = recipe.lsbController;
      if (!Number.isInteger(lsbController) || lsbController < 0 || lsbController > 127 || lsbController === controller) {
        return { ok: false, error: 'CC lsbController must be 0-127 and differ from controller' };
      }
      const encodingType = String(parameter?.encoding?.type ?? '');
      const lsbFirst = encodingType === 'u14-lsb-msb' || encodingType === 's14-lsb-msb';
      const [msb, lsb] = encoded.bytes.length > 1
        ? (lsbFirst ? [encoded.bytes[1], encoded.bytes[0]] : [encoded.bytes[0], encoded.bytes[1]])
        : [encoded.bytes[0] ?? 0, 0];
      bytes = [status, controller, msb & 0x7f, status, lsbController, lsb & 0x7f];
    }
  } else if (kind === 'nrpn' || kind === 'rpn') {
    // ONE builder for both, as in DeviceProfileEngine.cpp. They differ only in the controller pair
    // that selects the parameter number: 99/98 for an NRPN, 101/100 for an RPN. Writing the RPN case
    // out separately would be a second place for the 7- vs 14-bit value handling below to drift, and
    // this engine exists precisely to agree with the C++ one.
    const [selectMsb, selectLsb] = kind === 'rpn' ? [101, 100] : [99, 98];

    // valueResolution DECIDES, as it does in DeviceProfileEngine.cpp. This used to re-encode every
    // value to 14 bits and then guess from the result whether to send CC 38 — so a recipe declaring
    // `valueResolution: 7` still emitted a second message, with the value split across CC 6 and 38.
    // The C++ engine sends one. Every 7-bit NRPN in every profile was therefore built differently by
    // the two engines, and the fallback was the one people saw in the DPD preview.
    const resolution = Number(recipe.valueResolution) === 14 ? 14 : 7;
    bytes = [
      status, selectMsb, clampInt(recipe.parameterMsb, 0, 127),
      status, selectLsb, clampInt(recipe.parameterLsb, 0, 127),
    ];

    // Korg's data entry, as DeviceProfileEngine.cpp builds it: the low `lowBits` bits FIRST, on a
    // controller of their own (CC 63 on the minilogue family), then the rest on CC 6.
    const lowBitsController = recipe.lowBitsController;
    const lowBits = recipe.lowBits;
    if (lowBitsController !== undefined || lowBits !== undefined) {
      if (!Number.isInteger(lowBitsController) || lowBitsController < 0 || lowBitsController > 127
        || !Number.isInteger(lowBits) || lowBits < 1 || lowBits > 7) {
        return { ok: false, error: `${kind.toUpperCase()} lowBitsController must be 0-127 and lowBits 1-7` };
      }
      const value = Math.round(Number(encoded.number));
      const high = value >> lowBits;
      if (!Number.isInteger(value) || value < 0 || high > 127) {
        return { ok: false, error: `${kind.toUpperCase()} value ${value} does not fit ${7 + lowBits} bits` };
      }
      bytes.push(status, lowBitsController, value & ((1 << lowBits) - 1));
      bytes.push(status, 6, high);
    } else if (resolution === 14) {
      // Data entry is the MSB on CC 6 and the LSB on CC 38, whichever order the parameter keeps its
      // two bytes in elsewhere.
      const encodingType = String(parameter?.encoding?.type ?? '');
      const lsbFirst = encodingType === 'u14-lsb-msb';
      // A signed value keeps its two's complement bytes, low first: MSB on 6, LSB on 38 all the same.
      const value14 = encodingType === 's14-lsb-msb'
        ? { bytes: [encoded.bytes[1], encoded.bytes[0]] }
        : encoded.bytes.length > 1 && !lsbFirst
          ? encoded
          : encodeParameterValue({ id: parameterId, encoding: { type: 'u14' } }, encoded.number);
      if (value14.error) return { ok: false, error: value14.error };
      bytes.push(status, 6, value14.bytes[0] ?? 0);
      bytes.push(status, 38, value14.bytes[1] ?? 0);
    } else {
      bytes.push(status, 6, encoded.bytes[0] ?? 0);
    }

    // The null closes the selection, so a later CC 6 on the channel cannot land on this parameter by
    // accident. It uses the SAME pair that opened it. Not implemented here at all until now, so a
    // profile asking for it got it from the C++ engine and not from this one.
    if (recipe.nullAfterSend === true) {
      bytes.push(status, selectMsb, 127);
      bytes.push(status, selectLsb, 127);
    }
  } else if (kind === 'ccSequence') {
    // Several CCs on one channel, in the recipe's order, each carrying a fixed number or one of the
    // encoded value's bytes ("$byte0" is the first byte the encoding writes). What a 14-bit CC pair
    // is (MSB on n, LSB on n + 32), an NRPN that sends its data LSB first, and the CC lists Ctrlr
    // panels call Multi messages. MIRRORS DeviceProfileEngine.cpp compileCcSequence.
    const steps = Array.isArray(recipe.messages) ? recipe.messages : [];
    if (!steps.length) return { ok: false, error: 'CC sequence recipe has no messages' };
    for (const step of steps) {
      const controller = Number(step?.controller);
      if (!Number.isInteger(controller) || controller < 0 || controller > 127) {
        return { ok: false, error: 'CC sequence controller must be 0-127' };
      }
      const source = step?.value;
      const byteRef = typeof source === 'string' ? /^\$byte([0-7])$/.exec(source.trim()) : null;
      const value = byteRef ? encoded.bytes[Number(byteRef[1])] : Number(source);
      if (!Number.isInteger(value) || value < 0 || value > 127) {
        return { ok: false, error: `CC sequence value ${String(source)} is not a MIDI data byte` };
      }
      bytes.push(status, controller, value);
    }
  } else if (kind === 'sysex') {
    // This built a DIFFERENT message from DeviceProfileEngine.cpp, which is the one thing a fallback
    // engine is not allowed to do — it runs when the JUCE bridge is absent or a draft is being
    // edited, so the DPD preview disagreed with the export and you would "fix" a working profile to
    // match a broken picture of it. Four divergences, all of them here:
    //
    //   1. $checksum CLAMPED rather than masked — clampInt(sum, 0, 127). An F0 alone is 240, so
    //      essentially every real message produced exactly 127.
    //   2. $checksum summed the WHOLE message so far, including F0 and the manufacturer id. A
    //      checksum covers the address, size and data — never the header.
    //   3. $checksum ignored the recipe's declared type and always summed, so a profile saying
    //      "roland-7bit" got a plain sum — and this engine's own VERIFY path, which reads the type
    //      correctly, rejected what its build path had just produced.
    //   4. $address and $size were not handled AT ALL, and an unrecognised token fell through the
    //      loop silently, so a template using them was quietly built short.
    //
    // Now it mirrors the C++ exactly: a separate accumulator fed only by the tokens a checksum
    // covers, the declared algorithm applied to it, every token either resolved or reported, and the
    // same F0/F7 and data-byte checks at the end.
    const template = Array.isArray(recipe.template) ? recipe.template : [];
    const address = localPatternBytes(parameter.address ?? '', variables);
    const size = localPatternBytes(parameter.size ?? '', variables);
    const covered = [];
    const checksumType = String(recipe.checksum?.type ?? 'none');

    for (const token of template) {
      const text = String(token ?? '').trim();
      if (text === '$address') { bytes.push(...address); covered.push(...address); }
      else if (text === '$encodedValue') { bytes.push(...encoded.bytes); covered.push(...encoded.bytes); }
      else if (text === '$size') { bytes.push(...size); covered.push(...size); }
      else if (text === '$checksum') {
        if (checksumType === 'none') { bytes.push(0); continue; }
        const value = checksumBytes(checksumType, covered);
        if (value === undefined) {
          return { ok: false, error: `Unsupported checksum type "${checksumType}".` };
        }
        bytes.push(...value);
      } else if (text.startsWith('$')) {
        const resolved = clampInt(variables[text.slice(1)], 0, 127);
        if (!Number.isFinite(resolved)) {
          return { ok: false, error: `Variable ${text} is not a MIDI data byte` };
        }
        bytes.push(resolved);
      } else {
        if (!/^[0-9a-f]{1,2}$/i.test(text)) {
          return { ok: false, error: `Invalid hex byte in SysEx template: ${token}` };
        }
        bytes.push(parseInt(text, 16));
      }
    }

    if (bytes.length === 0 || bytes[0] !== 0xf0 || bytes.at(-1) !== 0xf7) {
      return { ok: false, error: 'SysEx transaction must start with F0 and end with F7' };
    }
    for (let index = 1; index < bytes.length - 1; index += 1) {
      if (bytes[index] < 0 || bytes[index] > 127) {
        return { ok: false, error: `SysEx data byte outside 0-127: ${bytesToHex([bytes[index]])}` };
      }
    }
  } else {
    return { ok: false, error: `Unsupported recipe kind "${kind}".` };
  }

  const hex = bytesToHex(bytes);
  return {
    ok: true,
    profileId: profile.id,
    deviceRole: request.deviceRole ?? DEFAULT_DEVICE_ROLE,
    parameterId,
    hex,
    transaction: {
      transactionId: request.requestId ?? 'local_dry_tx',
      deviceRole: request.deviceRole ?? DEFAULT_DEVICE_ROLE,
      parameterId,
      semanticValue: encoded.semantic ?? request.value,
      displayedValue: encoded.displayed,
      normalizedValue: encoded.normalized,
      encodedValueHex: bytesToHex(encoded.bytes),
      checksumStatus: kind === 'sysex' ? 'local' : 'none',
      hex,
      messages: [{ kind, hex, bytes }],
      policy: {
        mode: parameter?.sendPolicy?.mode ?? 'continuous',
        coalesce: parameter?.sendPolicy?.coalesce !== false,
        minIntervalMs: Number(parameter?.sendPolicy?.minIntervalMs ?? profile?.timing?.minDelayBetweenMessagesMs ?? 0),
        sendFinalOnRelease: parameter?.sendPolicy?.sendFinalOnRelease !== false,
        realtimeSafe: parameter?.access?.realtimeSafe !== false,
      },
    },
  };
}

function localDefaultStartupRequestId(profile) {
  const sync = Array.isArray(profile?.startup?.sync) ? profile.startup.sync : [];
  for (const step of sync) {
    if (typeof step === 'string' && step.trim()) return step.trim();
    const request = String(step?.request ?? '').trim();
    if (request) return request;
  }
  return String(profile?.requests?.[0]?.id ?? '').trim();
}

function localResolveByteToken(token, variables = {}) {
  const text = String(token ?? '').trim();
  if (text.startsWith('$')) return clampInt(variables[text.slice(1)], 0, 127);
  return /^[0-9a-f]{1,2}$/i.test(text) ? parseInt(text, 16) : 0;
}

function localPatternBytes(value, variables = {}) {
  const tokens = Array.isArray(value)
    ? value
    : String(value ?? '').split(/[\s,]+/).filter(Boolean);
  return tokens.map((token) => localResolveByteToken(token, variables));
}

export function localCompileIdentityRequest(profile, request = {}) {
  const variables = { channel: 1, deviceId: 16, ...(profile.variables ?? {}), ...(request.variables ?? {}) };
  const deviceId = localResolveByteToken(profile.identity?.requestDeviceId ?? '7F', variables);
  const bytes = [0xf0, 0x7e, deviceId, 0x06, 0x01, 0xf7];
  const hex = bytesToHex(bytes);
  return {
    ok: true,
    requestId: request.correlationId ?? `local_identity_${Date.now()}`,
    deviceRole: request.deviceRole ?? DEFAULT_DEVICE_ROLE,
    profileId: profile.id,
    deviceRequestId: 'identityRequest',
    expectedResponseKind: 'identity',
    status: 'Preview',
    pending: false,
    local: true,
    transaction: {
      transactionId: 'request_identityRequest',
      deviceRole: request.deviceRole ?? DEFAULT_DEVICE_ROLE,
      parameterId: 'identityRequest',
      semanticValue: true,
      displayedValue: 'Identity Request',
      normalizedValue: 1,
      encodedValueHex: hex,
      checksumStatus: 'none',
      hex,
      messages: [{ kind: 'sysex', hex, bytes }],
      policy: { mode: 'request', coalesce: false, minIntervalMs: 0, sendFinalOnRelease: true, realtimeSafe: false },
    },
  };
}

export function localMatchIdentityReply(profile, inputHex = '') {
  const bytes = normalizeHex(inputHex).split(' ').filter(Boolean).map((token) => parseInt(token, 16));
  if (bytes.length < 11 || bytes[0] !== 0xf0 || bytes[1] !== 0x7e || bytes[3] !== 0x06 || bytes[4] !== 0x02 || bytes.at(-1) !== 0xf7) {
    return { ok: false, matched: false, error: 'Not an identity reply.', values: {} };
  }
  const manufacturerLength = bytes[5] === 0 ? 3 : 1;
  const familyOffset = 5 + manufacturerLength;
  const modelOffset = familyOffset + 2;
  const revisionOffset = modelOffset + 2;
  const actual = {
    'identity.deviceId': bytesToHex([bytes[2]]),
    'identity.manufacturerId': bytesToHex(bytes.slice(5, 5 + manufacturerLength)),
    'identity.familyCode': bytesToHex(bytes.slice(familyOffset, familyOffset + 2)),
    'identity.modelNumber': bytesToHex(bytes.slice(modelOffset, modelOffset + 2)),
    'identity.revision': bytesToHex(bytes.slice(revisionOffset, -1)),
  };
  const variables = { channel: 1, deviceId: 16, ...(profile.variables ?? {}) };
  const expected = {
    'identity.manufacturerId': bytesToHex(localPatternBytes(profile.identity?.manufacturerId, variables)),
    'identity.familyCode': bytesToHex(localPatternBytes(profile.identity?.familyCode, variables)),
    'identity.modelNumber': bytesToHex(localPatternBytes(profile.identity?.modelNumber, variables)),
    'identity.revision': bytesToHex(localPatternBytes(profile.identity?.revision, variables)),
  };
  for (const [key, expectedValue] of Object.entries(expected)) {
    if (expectedValue && actual[key] !== expectedValue) {
      return { ok: false, matched: false, error: `${key} expected ${expectedValue} but got ${actual[key]}`, values: actual };
    }
  }
  return { ok: true, matched: true, values: actual };
}

export function localDumpDiagnostics(code, message, dumpId = '') {
  return [{ level: 'error', code, message, ...(dumpId ? { dumpId } : {}) }];
}

function localBytesStartWith(bytes = [], prefix = []) {
  return prefix.length <= bytes.length && prefix.every((byte, index) => bytes[index] === byte);
}

function localBytesEndWith(bytes = [], suffix = []) {
  if (suffix.length > bytes.length) return false;
  const offset = bytes.length - suffix.length;
  return suffix.every((byte, index) => bytes[offset + index] === byte);
}

function normalizeTextCodec(codec = '') {
  const value = String(codec || 'u7');
  if (value === 'ascii' || value === 'fixed-ascii') return 'text-ascii';
  if (value === 'nibbled-ascii' || value === 'packed-nibbled-ascii') return 'text-nibbled-ascii';
  return value;
}

function trimRightPad(text = '', padByte = 32) {
  let value = String(text ?? '');
  const pad = Number(padByte);
  if (!Number.isFinite(pad) || pad < 0 || pad > 127) return value.trimEnd();
  const padChar = String.fromCharCode(pad);
  while (value.endsWith(padChar)) value = value.slice(0, -1);
  return value.trimEnd();
}

// A name as an instrument stores it, as DeviceProfileEngine.cpp's dumpNameText reads it: a 00 byte
// ends it, and any other byte outside 32 - 127 is read as '?'. Both used to fail the whole dump, and
// the makers' own sounds have both: Waldorf's Blofeld and Microwave banks put display characters
// below 32 into names, Behringer's DeepMind banks pad names with 00 (tools/profiles/check-factory-banks.mjs,
// docs/device-profile-factory-banks.md). One character was costing every other parameter of the sound.
function dumpNameText(codes = []) {
  let text = '';
  for (const code of codes) {
    if (code === 0) break;
    text += code < 32 || code > 127 ? '?' : String.fromCharCode(code);
  }
  return text;
}

function localDecodeDumpParameterValue(parameter, bytes = [], offset = 0, codecOverride = null) {
  if (offset < 0 || offset >= bytes.length) {
    return { ok: false, error: `Dump value offset is outside message for ${parameter?.id ?? ''}` };
  }

  const type = String(parameter?.type ?? '');
  const encoding = codecOverride && typeof codecOverride === 'object'
    ? codecOverride
    : (parameter?.encoding && typeof parameter.encoding === 'object' ? parameter.encoding : {});
  let encodingType = String(encoding?.type ?? 'u7');

  if (type === 'text') {
    encodingType = normalizeTextCodec(encodingType);
    const length = Number(encoding?.length ?? 1);
    const pad = Number(encoding?.pad ?? 32);

    if (encodingType === 'text-ascii') {
      if (length <= 0 || offset + length > bytes.length) {
        return { ok: false, error: `Text dump value is outside message for ${parameter?.id ?? ''}` };
      }
      const text = dumpNameText(Array.from({ length }, (_, index) => bytes[offset + index]));
      return { ok: true, value: trimRightPad(text, pad) };
    }

    if (encodingType === 'text-nibbled-ascii') {
      const nibbles = Number(encoding?.nibbles ?? length * 2);
      if (length <= 0 || nibbles < length * 2 || offset + nibbles > bytes.length) {
        return { ok: false, error: `Nibbled text dump value is outside message for ${parameter?.id ?? ''}` };
      }
      const text = dumpNameText(Array.from({ length }, (_, index) => ((bytes[offset + (index * 2)] & 0x0f) << 4) | (bytes[offset + (index * 2) + 1] & 0x0f)));
      return { ok: true, value: trimRightPad(text, pad) };
    }

    return { ok: false, error: `Unsupported text dump codec: ${encodingType} for ${parameter?.id ?? ''}` };
  }

  let numeric = bytes[offset];
  if (encodingType === 'u14-msb-lsb' || encodingType === 'u14' || encodingType === '14bit') {
    if (offset + 1 >= bytes.length) return { ok: false, error: `14-bit dump value requires two bytes for ${parameter?.id ?? ''}` };
    numeric = ((bytes[offset] & 0x7f) << 7) | (bytes[offset + 1] & 0x7f);
  } else if (encodingType === 'nibbled') {
    const nibbles = Number(encoding?.nibbles ?? 2);
    if (nibbles <= 0 || offset + nibbles > bytes.length) {
      return { ok: false, error: `Nibbled dump value is outside message for ${parameter?.id ?? ''}` };
    }
    numeric = 0;
    for (let index = 0; index < nibbles; index += 1) {
      numeric = (numeric << 4) | (bytes[offset + index] & 0x0f);
    }
  } else if (encodingType === 's21-lsb-msb' || encodingType === 's21-msb-lsb') {
    if (offset + 2 >= bytes.length) return { ok: false, error: `21-bit dump value requires three bytes for ${parameter?.id ?? ''}` };
    const [hi, lo] = encodingType === 's21-msb-lsb' ? [offset, offset + 2] : [offset + 2, offset];
    numeric = ((bytes[hi] & 0x7f) << 14) | ((bytes[offset + 1] & 0x7f) << 7) | (bytes[lo] & 0x7f);
    if (numeric >= 1048576) numeric -= 2097152;
  } else if (encodingType === 's17-msb-lsb') {
    if (offset + 2 >= bytes.length) return { ok: false, error: `17-bit dump value requires three bytes for ${parameter?.id ?? ''}` };
    numeric = ((bytes[offset] & 0x07) << 14) | ((bytes[offset + 1] & 0x7f) << 7) | (bytes[offset + 2] & 0x7f);
    if (numeric >= 65536) numeric -= 131072;
  } else if (encodingType === 'u14-lsb-msb' || encodingType === 's14-lsb-msb') {
    // Least significant byte first, as DeviceProfileEngine.cpp reads it. It came back as its first
    // byte alone: 12345 (39 60) as 57. s14 is the same bits read as two's complement.
    if (offset + 1 >= bytes.length) return { ok: false, error: `14-bit dump value requires two bytes for ${parameter?.id ?? ''}` };
    numeric = ((bytes[offset + 1] & 0x7f) << 7) | (bytes[offset] & 0x7f);
    if (encodingType === 's14-lsb-msb' && numeric >= 8192) numeric -= 16384;
  } else if (encodingType === 'u8') {
    numeric = bytes[offset] & 0xff;                // a full byte, as an unpacked payload holds one
  } else if (encodingType === 'bitfields') {
    // A value put together from bit fields of an unpacked payload, as DeviceProfileEngine.cpp reads
    // it (that comment says why): parts, then a map or a shift and a ceiling.
    const parts = Array.isArray(encoding?.parts) ? encoding.parts : [];
    if (!parts.length) return { ok: false, error: `Bitfields dump codec requires parts for ${parameter?.id ?? ''}` };
    numeric = 0;
    let width = 0;
    for (const part of parts) {
      const at = offset + Number(part?.at ?? 0);
      const from = Number(part?.from ?? 0);
      const bits = Number(part?.bits ?? 8);
      const shift = Number(part?.shift ?? 0);
      if (!Number.isInteger(at) || at < 0 || at >= bytes.length || from < 0 || bits < 1 || from + bits > 8 || shift < 0 || shift > 24) {
        return { ok: false, error: `Bitfields dump codec part is outside the message for ${parameter?.id ?? ''}` };
      }
      numeric |= ((bytes[at] >> from) & ((1 << bits) - 1)) << shift;
      width = Math.max(width, shift + bits);
    }
    // Two's complement over the parts' width (the KRONOS keeps -99~+99 as a byte, 9DH~63H).
    if (encoding?.signed === true && width < 31 && numeric >= 2 ** (width - 1)) numeric -= 2 ** width;
    if (Array.isArray(encoding?.map)) {
      const pair = encoding.map.find((entry) => Array.isArray(entry) && entry.length === 2 && Number(entry[0]) === numeric);
      if (!pair) return { ok: false, error: `Bitfields dump value ${numeric} is not in the map for ${parameter?.id ?? ''}` };
      numeric = Number(pair[1]);
    } else {
      numeric >>= Math.max(0, Math.min(24, Number(encoding?.shiftRight ?? 0)));
      if (encoding?.max !== undefined) numeric = Math.min(numeric, Number(encoding.max));
    }
  } else if (encodingType === 's7') {
    // Signed 7-bit, the byte less its bias, as decodeParameterValue and DeviceProfileEngine.cpp read
    // it. A dump's s7 field came back as the raw byte here, so a pan of -10 read as 54.
    const signedOffset = Number(encoding?.signedOffset ?? 64);
    numeric = (bytes[offset] & 0x7f) - (Number.isFinite(signedOffset) ? signedOffset : 64);
  }

  if (type === 'choice' || type === 'enum') {
    const choice = (Array.isArray(parameter?.choices) ? parameter.choices : [])
      .find((item) => Number(item?.value) === numeric);
    if (choice) return { ok: true, value: String(choice.id ?? '') };
  }

  if (type === 'boolean' || type === 'momentary') {
    return { ok: true, value: numeric === Number(parameter?.trueValue ?? 1) };
  }

  // The wire number back to the value it stands for (encoding.table, else encoding.transform), as
  // DeviceProfileEngine.cpp decodeDumpParameterValue does.
  if (Array.isArray(encoding?.table)) {
    const value = tableFromWire({ ...parameter, encoding }, numeric);
    if (!Number.isFinite(value)) {
      return { ok: false, error: `Wire value ${numeric} is in no position of the wire table of ${parameter?.id ?? ''}` };
    }
    return { ok: true, value };
  }
  const transform = encoding?.transform;
  if (transform && typeof transform === 'object') {
    const value = transformFromWire(transform, numeric, parameter?.range);
    if (!Number.isFinite(value)) {
      return { ok: false, error: `Wire value ${numeric} stands for no value of ${parameter?.id ?? ''}` };
    }
    return { ok: true, value };
  }

  return { ok: true, value: numeric };
}

/** Korg-style 8-in-7 unpack, as dumpUnpack8to7 in DeviceProfileEngine.cpp: each group's first byte holds the others' top bits. */
function localUnpack8to7(wire, order, groupSize) {
  const out = [];
  const highFirst = order !== 'msb-low-first';
  for (let g = 0; g < wire.length; g += groupSize + 1) {
    const msb = wire[g];
    const count = Math.min(groupSize, wire.length - (g + 1));
    for (let i = 0; i < count; i += 1) {
      out.push((wire[g + 1 + i] & 0x7f) | (((msb >> (highFirst ? groupSize - 1 - i : i)) & 1) << 7));
    }
  }
  return out;
}

function localParseDumpWithDefinition(profile, dump, bytes = []) {
  const variables = { channel: 1, deviceId: 16, ...(profile?.variables ?? {}) };
  const dumpId = String(dump?.id ?? '');
  const dumpName = String(dump?.name ?? '');
  const prefix = localPatternBytes(dump?.matcher?.prefix, variables);
  const suffix = localPatternBytes(dump?.matcher?.suffix, variables);
  const payloadOffset = Number(dump?.payload?.offset ?? prefix.length);
  const payloadSize = Number(dump?.payload?.size ?? 0);
  const completion = dump?.completion && typeof dump.completion === 'object' ? dump.completion : {};
  const expectedMessageCount = Number(completion.expectedMessages ?? completion.expectedMessageCount ?? 1);
  let expectedBytes = Number(completion.expectedBytes ?? completion.byteCount ?? 0);
  let minimumBytes = Number(completion.minBytes ?? completion.minimumBytes ?? expectedBytes);
  const maximumBytes = Number(completion.maxBytes ?? completion.maximumBytes ?? 0);

  if (prefix.length && !localBytesStartWith(bytes, prefix)) {
    return { ok: false, error: `Dump prefix did not match ${dumpId}`, matchStatus: 'noMatch', receivedBytes: bytes.length };
  }

  if (suffix.length && !localBytesEndWith(bytes, suffix)) {
    const error = `Dump suffix did not match ${dumpId}`;
    return {
      ok: false,
      error,
      dumpId,
      dumpName,
      checksumStatus: 'none',
      matchStatus: 'partial',
      complete: false,
      expectedMessageCount,
      receivedMessageCount: 1,
      expectedBytes,
      receivedBytes: bytes.length,
      completion,
      diagnostics: localDumpDiagnostics('partial', error, dumpId),
      partialFailures: localDumpDiagnostics('partial', error, dumpId),
    };
  }

  const checksum = dump?.checksum && typeof dump.checksum === 'object' ? dump.checksum : null;
  if (payloadSize > 0 && !expectedBytes) {
    let requiredDataEnd = payloadOffset + payloadSize;
    if (checksum) requiredDataEnd = Math.max(requiredDataEnd, Number(checksum.byteOffset ?? requiredDataEnd) + 1);
    expectedBytes = requiredDataEnd + suffix.length;
    minimumBytes = expectedBytes;
  }

  const failMatched = (matchStatus, error, checksumStatus = 'none') => ({
    ok: false,
    error,
    dumpId,
    dumpName,
    checksumStatus,
    values: {},
    matchStatus,
    complete: false,
    expectedMessageCount,
    receivedMessageCount: 1,
    expectedBytes,
    receivedBytes: bytes.length,
    completion,
    diagnostics: localDumpDiagnostics(matchStatus, error, dumpId),
    ...(matchStatus === 'partial' ? { partialFailures: localDumpDiagnostics(matchStatus, error, dumpId) } : {}),
  });

  if (minimumBytes > 0 && bytes.length < minimumBytes) {
    return failMatched('partial', `Partial dump ${dumpId}: expected at least ${minimumBytes} byte(s), got ${bytes.length}`);
  }
  if (maximumBytes > 0 && bytes.length > maximumBytes) {
    return failMatched('noMatch', `Dump byte count for ${dumpId} is outside the expected range`);
  }

  let checksumStatus = 'none';
  if (checksum) {
    const fromOffset = Number(checksum.fromOffset ?? 0);
    const toOffset = Number(checksum.toOffset ?? bytes.length - 2);
    const byteOffset = Number(checksum.byteOffset ?? bytes.length - 2);
    if (fromOffset < 0 || toOffset >= bytes.length || fromOffset > toOffset || byteOffset < 0 || byteOffset >= bytes.length) {
      return failMatched('partial', 'Dump checksum range is outside message', 'error');
    }
    const type = String(checksum.type ?? '');
    // Two algorithms before this, with everything else hard-rejected — so a synth using an XOR or a
    // Kawai-style checksum could not have a working profile at all, while a SCRIPT could compute one.
    // The table is shared with ce.midi.checksum now, so the two vocabularies are one.
    const expected = checksumBytes(type, bytes.slice(fromOffset, toOffset + 1),
      { offset: checksum.offset });
    if (expected === undefined) {
      return failMatched('unsupportedChecksum', `Unsupported dump checksum type: ${type}`, 'error');
    }
    // A CRC does not fit in one byte, so a checksum field has a length. Declared explicitly when it
    // differs from the algorithm's natural width, which keeps every existing single-byte profile
    // reading exactly as it did.
    const byteCount = Math.max(1, Number(checksum.byteCount ?? expected.length));
    if (byteCount !== expected.length) {
      return failMatched('unsupportedChecksum',
        `Dump checksum "${type}" needs ${expected.length} byte(s) but the definition declares ${byteCount}`,
        'error');
    }
    if (byteOffset + byteCount > bytes.length) {
      return failMatched('partial', 'Dump checksum range is outside message', 'error');
    }
    const got = bytes.slice(byteOffset, byteOffset + byteCount);
    // A value the device takes in place of the sum (Waldorf: `A checksum of 7Fh is always accepted as
    // valid`), one byte each, for a one-byte checksum.
    const alsoAccept = (Array.isArray(checksum.alsoAccept) ? checksum.alsoAccept : []).map((b) => parseInt(String(b), 16));
    const accepted = byteCount === 1 && alsoAccept.includes(got[0]);
    if (!accepted && got.join(',') !== expected.join(',')) {
      return failMatched(
        'checksumFailed',
        `Dump checksum failed; expected ${bytesToHex(expected)} but got ${bytesToHex(got)}`,
        'error'
      );
    }
    checksumStatus = 'ok';
  }

  const mappings = Array.isArray(dump?.mappings) ? dump.mappings : [];
  // A member of a collection may carry no value of its own (a Yamaha Bulk Header or Footer, the
  // block of a part not laid out): it parses to nothing and counts toward the collection. Alone, a
  // definition that reads nothing is a mistake.
  if (mappings.length === 0 && !completion.collectionId) return failMatched('invalidDefinition', `Dump definition has no mappings: ${dumpId}`, checksumStatus);

  // A packed payload (Korg's 8-in-7) is unpacked first, so mapping offsets address the unpacked
  // bytes, as DeviceProfileEngine.cpp does. This engine read the wire bytes in place: every field
  // after the first group came back from the wrong byte, without its top bit.
  let decodeBytes = bytes;
  let decodeBase = payloadOffset;
  const pack = dump?.payload?.pack;
  if (pack?.type === 'packed8to7') {
    const groupSize = Math.max(1, Number(pack.groupSize ?? 7));
    const wireLength = payloadSize > 0 ? payloadSize + Math.ceil(payloadSize / groupSize) : 0;
    if (wireLength <= 0 || payloadOffset + wireLength > bytes.length) {
      return failMatched('partial', `Packed dump payload is outside message: ${dumpId}`, checksumStatus);
    }
    decodeBytes = localUnpack8to7(bytes.slice(payloadOffset, payloadOffset + wireLength), String(pack.packOrder ?? ''), groupSize);
    decodeBase = 0;
  }

  // A payload of records (the Groove Synthesis 3rd Wave's program dump: every setting as its NRPN
  // number and value, four bytes each) has no fixed place for a value. Its records are read first,
  // each a key and where it starts; a mapping then names the key it reads (`record`), and may say it
  // reads the one met while another key last held a value (`scope`: the 3rd Wave sets NRPN 0, the
  // part being edited, before each part's settings). A key the dump does not carry leaves its
  // parameter unread, as a parameter with no mapping is. DeviceProfileEngine.cpp reads them the same
  // way.
  const records = dump?.payload?.records && typeof dump.payload.records === 'object' ? dump.payload.records : null;
  const recordList = [];
  const width = (type) => (String(type ?? '') === 'u14' ? 2 : 1);
  const field = (at, type) => (width(type) === 2 ? ((bytes[at] & 0x7f) << 7) | (bytes[at + 1] & 0x7f) : bytes[at] & 0x7f);
  const keyAt = Number(records?.keyAt ?? 0);
  const valueAt = Number(records?.valueAt ?? 1);
  if (records) {
    const size = Number(records.size ?? 0);
    if (pack || !(size > 0) || keyAt < 0 || valueAt < 0 || keyAt + width(records.keyType) > size || valueAt + width(records.valueType) > size) {
      return failMatched('invalidDefinition', `Dump records are not a shape the engine reads: ${dumpId}`, checksumStatus);
    }
    let end = bytes.length - suffix.length;
    if (checksum) end = Math.min(end, Number(checksum.byteOffset ?? end));
    if (end < payloadOffset || (end - payloadOffset) % size !== 0) {
      return failMatched('partial', `Dump records do not fill the payload of ${dumpId}`, checksumStatus);
    }
    for (let at = payloadOffset; at < end; at += size) recordList.push({ key: field(at + keyAt, records.keyType), at });
  }

  const values = {};
  for (const mapping of mappings) {
    const parameterId = String(mapping?.parameter ?? '');
    const parameter = (profile?.parameters ?? []).find((item) => String(item?.id ?? '') === parameterId);
    if (!parameter) return failMatched('invalidDefinition', `Dump mapping references unknown parameter: ${parameterId}`, checksumStatus);

    let valueOffset = decodeBase + Number(mapping?.offset ?? 0);
    // `when`: a field whose meaning another byte of the payload selects (a KRONOS EXi slot's engine
    // settings, read only when the slot's Algorithm Type byte holds that engine), as
    // DeviceProfileEngine.cpp reads it. Unmet, the parameter is not read.
    const when = mapping?.when && typeof mapping.when === 'object' ? mapping.when : null;
    if (when) {
      const source = records ? bytes : decodeBytes;
      const at = decodeBase + Number(when.offset ?? -1);
      if (!Number.isInteger(at) || at < decodeBase || at >= source.length) {
        return failMatched('invalidDefinition', `Dump mapping condition is outside the payload: ${parameterId}`, checksumStatus);
      }
      if ((source[at] & 0xff) !== Number(when.value)) continue;
    }
    if (records) {
      const key = Number(mapping?.record ?? -1);
      if (!Number.isInteger(key) || key < 0) return failMatched('invalidDefinition', `Dump mapping names no record: ${parameterId}`, checksumStatus);
      const scope = mapping?.scope && typeof mapping.scope === 'object' ? mapping.scope : null;
      let held = -1;
      let found = null;
      for (const record of recordList) {
        if (record.key === key && (!scope || held === Number(scope.value ?? 0))) { found = record; break; }
        if (scope && record.key === Number(scope.record ?? -1)) held = field(record.at + valueAt, records.valueType);
      }
      if (!found) continue;
      valueOffset = found.at + valueAt;
    }

    const decoded = localDecodeDumpParameterValue(
      parameter,
      records ? bytes : decodeBytes,
      valueOffset,
      mapping?.codec ?? mapping?.nameCodec ?? null
    );
    if (!decoded.ok) {
      const status = String(decoded.error ?? '').startsWith('Unsupported') ? 'unsupportedCodec' : 'partial';
      return failMatched(status, decoded.error, checksumStatus);
    }
    values[parameterId] = decoded.value;
  }

  return {
    ok: true,
    error: '',
    dumpId,
    dumpName,
    checksumStatus,
    values,
    matchStatus: 'ok',
    complete: true,
    expectedMessageCount,
    receivedMessageCount: 1,
    expectedBytes,
    receivedBytes: bytes.length,
    completion,
    diagnostics: [],
    partialFailures: [],
  };
}

/**
 * Build a dump message from parameter values — the encode direction, mirroring
 * `DeviceProfileEngine::buildDumpMessage` on the C++ side.
 *
 * TWO IMPLEMENTATIONS, ON PURPOSE, and it is worth saying why rather than leaving it to be
 * discovered. The Player has a real DeviceProfileEngine in-process; the editor preview does not, and
 * a script running in the preview would otherwise get null where the exported plugin gives bytes.
 * That asymmetry is exactly what `scripting-runtime-gaps.md` existed to record (a design note, deleted
 * with the rest of CE_Application/docs in 2d436ba), and this closes the preview half of it.
 *
 * The two are kept honest the same way the parsers are: they share the profile shape, they share the
 * checksum table (`utils/checksums.js`, the same vocabulary `ce.midi.checksum` answers from), and
 * each is round-trip tested against ITS OWN parser. A builder that agrees with its parser and a
 * parser that agrees across languages is enough — that is the property the existing local/native
 * parse tests already establish.
 *
 * Framing, in the order that matters: prefix, payload at its declared offset, room reserved for the
 * checksum field, then the suffix. The reservation is not fussiness — in the Roland shape the
 * checksum sits BETWEEN the last data byte and F7, so appending the suffix first writes the checksum
 * on top of F7 and produces a message that neither ends correctly nor verifies.
 */
export function localBuildDumpMessage(profile, dumpId = '', values = {}) {
  const fail = (error) => ({ ok: false, error, dumpId: String(dumpId), hex: '', bytes: [] });

  const dumps = Array.isArray(profile?.dumpDefinitions) ? profile.dumpDefinitions : [];
  if (dumps.length === 0) return fail('Profile has no dump definitions');

  // By id, then by name — a script author reaches for whichever the DPD shows them.
  const key = String(dumpId);
  const dump = dumps.find((d) => String(d?.id ?? '') === key)
    ?? dumps.find((d) => String(d?.name ?? '') === key);
  if (!dump) return fail(`No dump definition named: ${key}`);

  const variables = profile?.variables ?? {};
  const prefix = localPatternBytes(dump?.matcher?.prefix, variables);
  const suffix = localPatternBytes(dump?.matcher?.suffix, variables);
  const payloadOffset = Number(dump?.payload?.offset ?? prefix.length);
  const payloadSize = Number(dump?.payload?.size ?? 0);
  if (!(payloadSize > 0)) return fail(`Dump definition has no payload size: ${dump.id ?? key}`);

  const mappings = Array.isArray(dump?.mappings) ? dump.mappings : [];
  if (mappings.length === 0) return fail(`Dump definition has no mappings: ${dump.id ?? key}`);

  const defaultByte = Number(dump?.payload?.defaultByte ?? 0) & 0x7f;
  const body = new Array(payloadSize).fill(defaultByte);

  const parameters = Array.isArray(profile?.parameters) ? profile.parameters : [];
  const unmapped = [];
  const consumed = new Set();

  for (const mapping of mappings) {
    const parameterId = String(mapping?.parameter ?? '');
    const parameter = parameters.find((entry) => String(entry?.id ?? '') === parameterId);
    if (!parameter) return fail(`Dump mapping references unknown parameter: ${parameterId}`);

    // A value the caller did not supply leaves the definition's default bytes in place. The normal
    // case for a panel that covers part of a dump, so it is reported rather than refused.
    if (!Object.prototype.hasOwnProperty.call(values ?? {}, parameterId)) {
      unmapped.push(parameterId);
      continue;
    }
    consumed.add(parameterId);

    // A mapping's codec, when it gives one, is how this dump keeps the value, as the parser reads it
    // (localDecodeDumpParameterValue's override). Built with the parameter's own encoding instead, a
    // field the dump keeps LSB-first went out MSB-first, or as one byte.
    const codec = mapping?.codec ?? mapping?.nameCodec ?? null;
    const encodeAs = codec && typeof codec === 'object' ? { ...parameter, encoding: codec } : parameter;
    const encoded = encodeParameterValue(encodeAs, values[parameterId]);
    if (encoded?.error) return fail(`Cannot encode ${parameterId}: ${encoded.error}`);

    const offset = Number(mapping?.offset ?? 0);
    // A `when` field is written only where the dump being built already holds the selecting value.
    const when = mapping?.when && typeof mapping.when === 'object' ? mapping.when : null;
    if (when && (body[Number(when.offset)] ?? -1) !== Number(when.value)) {
      consumed.delete(parameterId);
      unmapped.push(parameterId);
      continue;
    }
    if (offset < 0 || offset + encoded.bytes.length > body.length) {
      return fail(`Mapping for ${parameterId} writes outside the payload `
        + `(offset ${offset}, ${encoded.bytes.length} byte(s), payload ${payloadSize})`);
    }
    for (let i = 0; i < encoded.bytes.length; i += 1) body[offset + i] = encoded.bytes[i] & 0x7f;
  }

  const unknown = Object.keys(values ?? {}).filter((id) => !consumed.has(id) && !unmapped.includes(id));

  const bytes = [...prefix];
  while (bytes.length < payloadOffset) bytes.push(0);
  bytes.push(...body);

  const checksum = dump?.checksum;
  if (checksum) {
    const reserveAt = Number(checksum.byteOffset ?? bytes.length);
    const reserveCount = Math.max(1, Number(checksum.byteCount ?? 1));
    while (bytes.length < reserveAt + reserveCount) bytes.push(0);
  }
  bytes.push(...suffix);

  let checksumStatus = 'none';
  if (checksum) {
    const fromOffset = Number(checksum.fromOffset ?? 0);
    const toOffset = Number(checksum.toOffset ?? bytes.length - 2);
    const byteOffset = Number(checksum.byteOffset ?? bytes.length - 2);
    if (fromOffset < 0 || toOffset >= bytes.length || fromOffset > toOffset || byteOffset < 0) {
      return fail('Dump checksum range is outside the built message');
    }
    const computed = checksumBytes(String(checksum.type ?? ''), bytes.slice(fromOffset, toOffset + 1),
      { offset: checksum.offset });
    if (!computed?.length) return fail(`Unsupported dump checksum type: ${checksum.type}`);
    const count = Math.max(1, Number(checksum.byteCount ?? computed.length));
    if (byteOffset + count > bytes.length) return fail('Dump checksum does not fit in the built message');
    for (let i = 0; i < count && i < computed.length; i += 1) bytes[byteOffset + i] = computed[i];
    checksumStatus = 'ok';
  }

  return {
    ok: true,
    dumpId: String(dump.id ?? key),
    dumpName: String(dump.name ?? ''),
    bytes,
    hex: bytesToHex(bytes),
    checksumStatus,
    unmapped,
    unknown,
  };
}

export function localParseDumpMessage(profile, inputHex = '') {
  const parsed = parseRawMidiHexText(inputHex);
  if (!parsed.ok) {
    return {
      ok: false,
      error: parsed.error,
      values: {},
      checksumStatus: 'none',
      matchStatus: parsed.error.includes('end with F7') ? 'partial' : 'invalidMidiData',
      diagnostics: localDumpDiagnostics(parsed.error.includes('end with F7') ? 'partial' : 'invalidMidiData', parsed.error),
    };
  }

  const bytes = parsed.bytes;
  for (let index = 1; index < bytes.length - 1; index += 1) {
    if (bytes[0] === 0xf0 && (bytes[index] < 0 || bytes[index] > 127)) {
      const error = `SysEx data byte outside 0-127: ${bytesToHex([bytes[index]])}`;
      return { ok: false, error, values: {}, checksumStatus: 'none', matchStatus: 'invalidMidiData', diagnostics: localDumpDiagnostics('invalidMidiData', error) };
    }
  }

  const dumps = Array.isArray(profile?.dumpDefinitions) ? profile.dumpDefinitions : [];
  if (dumps.length === 0) {
    return { ok: false, error: 'Profile has no dump definitions', values: {}, checksumStatus: 'none', matchStatus: 'noDefinitions', diagnostics: localDumpDiagnostics('noDefinitions', 'Profile has no dump definitions') };
  }

  let best = null;
  let bestRank = -1;
  for (const dump of dumps) {
    const parsedDump = localParseDumpWithDefinition(profile, dump, bytes);
    if (parsedDump.ok) return parsedDump;
    const rank = ['checksumFailed', 'unsupportedCodec'].includes(parsedDump.matchStatus)
      ? 4
      : parsedDump.matchStatus === 'partial'
        ? 3
        : parsedDump.dumpId
          ? 2
          : parsedDump.matchStatus === 'noMatch'
            ? 1
            : 0;
    if (rank >= bestRank) {
      best = parsedDump;
      bestRank = rank;
    }
  }
  return best ?? { ok: false, error: 'No dump definition matched message', values: {}, checksumStatus: 'none', matchStatus: 'noMatch', diagnostics: localDumpDiagnostics('noMatch', 'No dump definition matched message') };
}

function rangesForMissingCoverage(expectedBytes = 0, covered = new Set()) {
  const ranges = [];
  let start = -1;
  for (let offset = 0; offset < expectedBytes; offset += 1) {
    const missing = !covered.has(offset);
    if (missing && start < 0) start = offset;
    if ((!missing || offset === expectedBytes - 1) && start >= 0) {
      const end = missing && offset === expectedBytes - 1 ? offset : offset - 1;
      ranges.push({ label: 'missing', start, length: end - start + 1, end });
      start = -1;
    }
  }
  return ranges;
}

export function localCollectDumpMessages(profile, hexMessages = []) {
  const values = {};
  const messages = [];
  const receivedRanges = [];
  const duplicateRanges = [];
  const diagnostics = [];
  const covered = new Set();
  let collectionId = '';
  let expectedMessageCount = 0;
  let expectedBytes = 0;
  let parsedMessageCount = 0;
  let failedMessageCount = 0;
  // A collection whose size the instrument decides (a Yamaha Performance: as many part blocks as it
  // has parts) names the dump that ends it, its Bulk Footer, and is complete when that arrives.
  let endsWith = '';
  let ended = false;

  for (const hex of hexMessages) {
    const parsed = localParseDumpMessage(profile, hex);
    messages.push({
      ok: parsed.ok,
      dumpId: parsed.dumpId,
      dumpName: parsed.dumpName,
      matchStatus: parsed.matchStatus,
      complete: parsed.complete,
      expectedBytes: parsed.expectedBytes,
      receivedBytes: parsed.receivedBytes,
      checksumStatus: parsed.checksumStatus,
      error: parsed.error,
    });

    diagnostics.push(...(parsed.diagnostics ?? []));
    if (!parsed.ok) {
      failedMessageCount += 1;
      continue;
    }

    parsedMessageCount += 1;
    const completion = parsed.completion && typeof parsed.completion === 'object' ? parsed.completion : {};
    if (!endsWith && completion.endsWith) endsWith = String(completion.endsWith);
    if (parsed.dumpId && parsed.dumpId === String(completion.endsWith ?? '')) ended = true;
    const parsedCollectionId = String(completion.collectionId ?? '');
    if (!collectionId) collectionId = parsedCollectionId || String(parsed.dumpId ?? '');
    else if (parsedCollectionId && parsedCollectionId !== collectionId) {
      diagnostics.push(...localDumpDiagnostics('mixedCollection', `Dump message belongs to a different collection: ${parsedCollectionId}`, parsed.dumpId));
    }

    expectedMessageCount = Math.max(expectedMessageCount, Number(completion.expectedMessages ?? completion.expectedMessageCount ?? parsed.expectedMessageCount ?? 0));
    const collectionBytes = Number(completion.collectionBytes ?? completion.totalBytes ?? completion.expectedCollectionBytes ?? 0);
    if (collectionBytes > 0) expectedBytes = Math.max(expectedBytes, collectionBytes);
    else if (!expectedBytes) expectedBytes = Math.max(expectedBytes, Number(parsed.expectedBytes ?? 0));

    const addressRange = completion.addressRange ?? completion.range ?? {};
    const start = Number(addressRange.start ?? covered.size);
    const length = Number(addressRange.length ?? parsed.expectedBytes ?? parsed.receivedBytes ?? 0);
    const label = String(addressRange.label ?? parsed.dumpId ?? 'range');
    receivedRanges.push({ label, start, length, end: start + Math.max(0, length) - 1, sourceId: parsed.dumpId });
    for (let offset = start; offset < start + length; offset += 1) {
      if (covered.has(offset)) duplicateRanges.push({ label: 'duplicate', start: offset, length: 1, end: offset, sourceId: parsed.dumpId });
      covered.add(offset);
    }

    Object.assign(values, parsed.values ?? {});
  }

  // Ended, the collection is as many messages as came: the footer is what says so.
  if (ended || !expectedMessageCount) expectedMessageCount = hexMessages.length;
  const missingRanges = expectedBytes > 0 ? rangesForMissingCoverage(expectedBytes, covered) : [];
  const counted = endsWith ? ended : hexMessages.length >= expectedMessageCount;
  const complete = failedMessageCount === 0 && counted && missingRanges.length === 0;
  const ok = failedMessageCount === 0;
  const status = complete ? 'complete' : ok ? 'partial' : 'error';
  const error = complete ? '' : failedMessageCount > 0 ? `${failedMessageCount} dump message(s) failed` : 'Dump collection incomplete';
  if (!complete) diagnostics.push(...localDumpDiagnostics(status, error, collectionId));

  return {
    ok,
    complete,
    status,
    error,
    collectionId,
    expectedMessageCount,
    receivedMessageCount: hexMessages.length,
    parsedMessageCount,
    failedMessageCount,
    expectedBytes,
    receivedBytes: covered.size,
    values,
    messages,
    receivedRanges,
    missingRanges,
    duplicateRanges,
    diagnostics,
    local: true,
  };
}

export function localCompileDeviceRequest(profile, request = {}) {
  const requestId = String(request.request || request.deviceRequestId || localDefaultStartupRequestId(profile)).trim();
  if (!requestId) return { ok: false, error: 'Profile has no startup request.' };

  const deviceRequest = (profile.requests ?? []).find((item) => String(item?.id ?? '') === requestId);
  if (!deviceRequest) return { ok: false, error: `Device request "${requestId}" was not found.` };

  const variables = { channel: 1, deviceId: 16, ...(profile.variables ?? {}), ...(request.variables ?? {}) };
  const bytes = [];
  for (const token of Array.isArray(deviceRequest.template) ? deviceRequest.template : []) {
    const text = String(token ?? '').trim();
    if (text.startsWith('$') || /^[0-9a-f]{1,2}$/i.test(text)) bytes.push(localResolveByteToken(text, variables));
  }

  const kind = String(deviceRequest.kind ?? (bytes[0] === 0xf0 ? 'sysex' : 'raw'));
  const expectedDumpId = String(deviceRequest.response?.dump ?? (String(deviceRequest.response?.kind ?? '') === 'bulkDump' ? deviceRequest.response?.collectionId : undefined) ?? deviceRequest.expectedDump ?? '');
  const continueRequestId = String(deviceRequest.response?.continueRequest ?? deviceRequest.continueRequest ?? '');
  const expectedResponseKind = deviceRequest.response?.identity === true || String(deviceRequest.response?.kind ?? '') === 'identity'
    ? 'identity'
    : 'dump';
  const hex = bytesToHex(bytes);
  return {
    ok: true,
    requestId: request.correlationId ?? `local_sync_${Date.now()}`,
    deviceRole: request.deviceRole ?? DEFAULT_DEVICE_ROLE,
    profileId: profile.id,
    deviceRequestId: requestId,
    expectedResponseKind,
    expectedDumpId,
    continueRequestId,
    status: 'Preview',
    pending: false,
    local: true,
    transaction: {
      transactionId: `request_${requestId}`,
      deviceRole: request.deviceRole ?? DEFAULT_DEVICE_ROLE,
      parameterId: requestId,
      semanticValue: true,
      displayedValue: deviceRequest.name ?? requestId,
      normalizedValue: 1,
      encodedValueHex: hex,
      checksumStatus: 'none',
      hex,
      messages: [{ kind, hex, bytes }],
      policy: {
        mode: 'request',
        coalesce: false,
        minIntervalMs: Number(deviceRequest.minIntervalMs ?? 0),
        sendFinalOnRelease: true,
        realtimeSafe: false,
      },
    },
    pendingRequests: [],
  };
}

function presetScanSlots(presetBrowser = {}) {
  if (Array.isArray(presetBrowser.slots)) return presetBrowser.slots.map((slot) => Number(slot)).filter(Number.isFinite);
  const start = Number(presetBrowser.startSlot ?? 0);
  const count = Number(presetBrowser.slotCount ?? 0);
  const end = Number(presetBrowser.endSlot ?? (count > 0 ? start + count - 1 : start - 1));
  const slots = [];
  for (let slot = start; slot <= end; slot += 1) slots.push(slot);
  return slots;
}

/**
 * What a slot is besides its number, for a request or recall to use: `program`, its number within
 * its bank; `bank`, which bank (from 0); `bankMsb` and `bankLsb`, the bank's Bank Select values (0
 * where it declares none). A Mopho asks for a program by bank and program, not by slot.
 */
function presetSlotVariables(profile, slot) {
  const info = presetSlotInfo(profile, slot);
  const bank = presetBankForSlot(profile?.presets, slot);
  return {
    program: info.program,
    bank: info.bankIndex,
    bankMsb: clampInt(bank?.bankMsb ?? 0, 0, 127),
    bankLsb: clampInt(bank?.bankLsb ?? 0, 0, 127),
  };
}

export function localBuildPresetListScan(profile, options = {}) {
  const presetBrowser = profile?.presetBrowser ?? {};
  // The informal presetBrowser field wins for compatibility; the structured preset model
  // (presets.nameRequest + bank slot ranges) backs it up.
  const nameRequest = profile?.presets?.nameRequest ?? {};
  const request = String(options.request || presetBrowser.request || presetBrowser.nameRequest || nameRequest.request || '').trim();
  const slotVariable = String(options.slotVariable || presetBrowser.slotVariable || nameRequest.slotVariable || 'slot');
  if (!request) return { ok: false, error: 'Preset browser needs a request id.' };

  let scanSlots = Array.isArray(options.slots)
    ? options.slots.map((slot) => Number(slot)).filter(Number.isFinite)
    : presetScanSlots(presetBrowser);
  if (scanSlots.length === 0) scanSlots = presetModelSlots(profile?.presets);
  if (scanSlots.length === 0) return { ok: false, error: 'Preset browser has no slots to scan.' };

  const entries = scanSlots.map((slot) => {
    const compiled = localCompileDeviceRequest(profile, {
      correlationId: `preset_scan_${slot}`,
      deviceRole: options.deviceRole ?? DEFAULT_DEVICE_ROLE,
      profileId: profile.id,
      request,
      variables: { ...presetSlotVariables(profile, slot), [slotVariable]: slot },
    });
    return {
      slot,
      request,
      requestHex: compiled?.transaction?.hex ?? '',
      ok: compiled.ok === true,
      error: compiled.error ?? '',
      status: compiled.ok === true ? 'ready' : 'error',
    };
  });

  return {
    ok: entries.every((entry) => entry.ok),
    profileId: profile.id,
    deviceRole: options.deviceRole ?? DEFAULT_DEVICE_ROLE,
    request,
    total: entries.length,
    pending: 0,
    entries,
    local: true,
  };
}

// ── Preset model (profile.presets: banks / recall / nameRequest / initPatch) ──

export function presetBankForSlot(presets, slot) {
  const banks = Array.isArray(presets?.banks) ? presets.banks : [];
  const number = Number(slot);
  return banks.find((bank) => {
    const start = Number(bank?.startSlot);
    const count = Number(bank?.slotCount);
    return Number.isInteger(start) && Number.isInteger(count) && number >= start && number < start + count;
  }) ?? null;
}

// What a slot IS: its bank, factory/user role, writability (drives ROM-write blocking) and, when the
// profile ships a factory catalog, its name. The live scan says what's in the slot NOW; this is the model.
export function presetSlotInfo(profile, slot) {
  const presets = profile?.presets;
  const bank = presetBankForSlot(presets, slot);
  const number = Number(slot);
  if (!bank) {
    return { slot: number, bankId: '', bankLabel: '', bankIndex: 0, role: 'user', writable: true, program: clampInt(number, 0, 127), catalogName: '', inBank: false };
  }
  const start = Number(bank.startSlot);
  const role = String(bank.role ?? 'user');
  const index = number - start;
  return {
    slot: number,
    bankId: String(bank.id ?? ''),
    bankLabel: String(bank.label ?? bank.id ?? ''),
    // Which bank, counted from 0 in the order the profile lists them: what a request naming a bank
    // by its number (`$bank`) is sent.
    bankIndex: Math.max(0, presets.banks.indexOf(bank)),
    role,
    writable: bank.writable != null ? bank.writable === true : role === 'user',
    program: clampInt(Number(bank.programBase ?? 0) + index, 0, 127),
    catalogName: Array.isArray(bank.names) ? String(bank.names[index] ?? '') : '',
    // Per slot, falling back to the bank's own tag. `categories` is indexed the same way `names`
    // is — slot - startSlot — so a bank can carry one tag for all of it, a tag per slot, or a
    // per-slot list with gaps the bank tag fills.
    category: String(
      (Array.isArray(bank.categories) ? bank.categories[index] : '') || bank.category || '',
    ),
    inBank: true,
  };
}

export function presetModelSlots(presets) {
  const banks = Array.isArray(presets?.banks) ? presets.banks : [];
  return banks.flatMap((bank) => {
    const start = Number(bank?.startSlot);
    const count = Number(bank?.slotCount);
    if (!Number.isInteger(start) || !Number.isInteger(count)) return [];
    return Array.from({ length: count }, (_, index) => start + index);
  });
}

// "Recall slot S": the parameterized action from the preset model, compiled to concrete messages.
// pc / bankPc share the panel's channel-voice conventions; sysex resolves a template like the other
// local compiles. bankPc yields SEPARATE messages (CC0 [+CC32] then PC) — the raw-send door takes one
// MIDI message per call, so the caller sends them in order.
export function localCompilePresetRecall(profile, request = {}) {
  const presets = profile?.presets;
  if (!presets || typeof presets !== 'object') return { ok: false, error: 'Profile has no preset model (presets block).' };
  const recall = presets.recall;
  if (!recall || typeof recall !== 'object') return { ok: false, error: 'Preset model has no recall action.' };

  const slot = Number(request.slot);
  if (!Number.isInteger(slot) || slot < 0) return { ok: false, error: 'Preset recall needs an integer slot >= 0.' };
  const info = presetSlotInfo(profile, slot);
  const banks = Array.isArray(presets.banks) ? presets.banks : [];
  if (banks.length > 0 && !info.inBank) return { ok: false, error: `Slot ${slot} is not inside any preset bank.` };

  const variables = { channel: 1, deviceId: 16, ...(profile.variables ?? {}), ...(request.variables ?? {}) };
  const channel = clampInt(recall.channel ?? variables.channel ?? 1, 1, 16);
  const bank = presetBankForSlot(presets, slot);
  const bankMsb = bank?.bankMsb;
  const bankLsb = bank?.bankLsb;
  const kind = String(recall.kind ?? '');
  const messages = [];

  if (kind === 'pc' || kind === 'bankPc') {
    if (kind === 'bankPc') {
      const cc = 0xb0 + channel - 1;
      if (bankMsb != null) messages.push({ kind: 'raw', bytes: [cc, 0, clampInt(bankMsb, 0, 127)] });
      if (bankLsb != null) messages.push({ kind: 'raw', bytes: [cc, 32, clampInt(bankLsb, 0, 127)] });
    }
    messages.push({ kind: 'raw', bytes: [0xc0 + channel - 1, info.program] });
  } else if (kind === 'sysex') {
    const template = Array.isArray(recall.template) ? recall.template : [];
    if (template.length === 0) return { ok: false, error: 'SysEx preset recall has no template.' };
    const recallVariables = {
      ...variables,
      slot,
      program: info.program,
      bank: info.bankIndex,
      bankMsb: clampInt(bankMsb ?? 0, 0, 127),
      bankLsb: clampInt(bankLsb ?? 0, 0, 127),
    };
    const bytes = [];
    // Checksum span: from/to are template tokens ("$slot"); default = everything after $deviceId
    // (else after F0) up to the $checksum token. Recorded per token so markers resolve to byte ranges.
    const tokenRanges = [];
    let checksumAt = -1;
    for (const token of template) {
      const text = String(token ?? '').trim();
      const from = bytes.length;
      if (text === '$checksum') {
        checksumAt = bytes.length;
        bytes.push(0); // patched below
      } else if (text.startsWith('$')) {
        const key = text.slice(1);
        if (!(key in recallVariables)) return { ok: false, error: `Variable ${text} is not defined for preset recall` };
        bytes.push(clampInt(recallVariables[key], 0, 127));
      } else {
        if (!/^[0-9a-f]{1,2}$/i.test(text)) return { ok: false, error: `Invalid hex byte in recall template: ${token}` };
        bytes.push(parseInt(text, 16));
      }
      tokenRanges.push({ token: text, from, to: bytes.length - 1 });
    }
    const checksumType = String(recall.checksum?.type ?? 'none');
    if (checksumAt >= 0 && checksumType !== 'none') {
      const markerRange = (marker) => tokenRanges.find((range) => range.token === marker);
      const fromRange = markerRange(String(recall.checksum?.from ?? ''));
      const toRange = markerRange(String(recall.checksum?.to ?? ''));
      const deviceIdRange = markerRange('$deviceId');
      const start = fromRange ? fromRange.from : (deviceIdRange ? deviceIdRange.to + 1 : 1);
      const end = toRange ? toRange.to : checksumAt - 1;
      if (start > end) return { ok: false, error: 'Preset recall checksum range is empty.' };
      const value = checksumBytes(checksumType, bytes.slice(start, end + 1));
      if (value === undefined) return { ok: false, error: `Unsupported checksum type "${checksumType}".` };
      bytes.splice(checksumAt, 1, ...value);
    }
    if (bytes.length === 0 || bytes[0] !== 0xf0 || bytes.at(-1) !== 0xf7) {
      return { ok: false, error: 'SysEx preset recall must start with F0 and end with F7' };
    }
    for (let index = 1; index < bytes.length - 1; index += 1) {
      if (bytes[index] < 0 || bytes[index] > 127) {
        return { ok: false, error: `SysEx data byte outside 0-127: ${bytesToHex([bytes[index]])}` };
      }
    }
    messages.push({ kind: 'sysex', bytes });
  } else {
    return { ok: false, error: `Unsupported preset recall kind "${kind}".` };
  }

  const withHex = messages.map((message) => ({ ...message, hex: bytesToHex(message.bytes) }));
  return {
    ok: true,
    profileId: profile.id,
    deviceRole: request.deviceRole ?? DEFAULT_DEVICE_ROLE,
    slot,
    bankId: info.bankId,
    program: info.program,
    channel,
    kind,
    hex: withHex.map((message) => message.hex).join(' '),
    messages: withHex,
  };
}

export function validateLocalProfileSource(profileId, source = '') {
  const parsed = parseProfileJSON(source);
  if (!parsed.ok) {
    return { profileId, ok: false, error: parsed.error, validation: [{ level: 'error', path: '$', message: parsed.error }] };
  }

  const profile = parsed.profile;
  const validation = [];
  const parameters = Array.isArray(profile.parameters) ? profile.parameters : [];
  const recipes = Array.isArray(profile.messageRecipes) ? profile.messageRecipes : [];
  const tests = Array.isArray(profile.tests) ? profile.tests : [];
  const dumps = Array.isArray(profile.dumpDefinitions) ? profile.dumpDefinitions : [];
  const parameterIds = new Set();
  const recipeIds = new Set();
  const requestIds = new Set((Array.isArray(profile.requests) ? profile.requests : []).map((request) => String(request?.id ?? '')));
  const dumpIds = new Set(dumps.map((dump) => String(dump?.id ?? '')));

  if (!profile.id) validation.push({ level: 'error', path: 'id', message: 'Profile id is required.' });
  if (parameters.length === 0) validation.push({ level: 'error', path: 'parameters', message: 'Add at least one parameter.' });
  if (recipes.length === 0) validation.push({ level: 'error', path: 'messageRecipes', message: 'Add at least one message recipe.' });
  if (tests.length === 0) validation.push({ level: 'warning', path: 'tests', message: 'Add at least one test vector.' });

  for (const [index, parameter] of parameters.entries()) {
    const id = String(parameter?.id ?? '').trim();
    if (!id) validation.push({ level: 'error', path: `parameters.${index}.id`, message: 'Parameter id is required.' });
    else if (parameterIds.has(id)) validation.push({ level: 'error', path: `parameters.${index}.id`, message: `Duplicate parameter id "${id}".` });
    parameterIds.add(id);
  }

  for (const [index, recipe] of recipes.entries()) {
    const id = String(recipe?.id ?? '').trim();
    if (!id) validation.push({ level: 'error', path: `messageRecipes.${index}.id`, message: 'Recipe id is required.' });
    else if (recipeIds.has(id)) validation.push({ level: 'error', path: `messageRecipes.${index}.id`, message: `Duplicate recipe id "${id}".` });
    recipeIds.add(id);
  }

  for (const [index, request] of (Array.isArray(profile.requests) ? profile.requests : []).entries()) {
    const id = String(request?.id ?? '').trim();
    if (!id) validation.push({ level: 'error', path: `requests.${index}.id`, message: 'Device request id is required.' });
    if (!Array.isArray(request?.template) || request.template.length === 0) {
      validation.push({ level: 'error', path: `requests.${index}.template`, message: 'Device request requires a template.' });
    }
    const responseDump = String(request?.response?.dump ?? request?.expectedDump ?? '').trim();
    if (responseDump && !dumpIds.has(responseDump)) {
      validation.push({ level: 'error', path: `requests.${index}.response.dump`, message: `Unknown dump definition "${responseDump}".` });
    }
  }

  for (const [index, step] of (Array.isArray(profile.startup?.sync) ? profile.startup.sync : []).entries()) {
    const request = typeof step === 'string' ? step : String(step?.request ?? '');
    if (request && !requestIds.has(request)) {
      validation.push({ level: 'error', path: `startup.sync.${index}.request`, message: `Unknown startup request "${request}".` });
    }
  }

  const presetRequest = String(profile.presetBrowser?.request ?? profile.presetBrowser?.nameRequest ?? '');
  if (presetRequest && !requestIds.has(presetRequest)) {
    validation.push({ level: 'error', path: 'presetBrowser.request', message: `Unknown preset request "${presetRequest}".` });
  }

  // The structured preset model (banks / recall / nameRequest / initPatch) — same shape as the DPD
  // schema's $defs.presets, carried into the legacy profile by emit-legacy-core.
  const presets = profile.presets;
  if (presets && typeof presets === 'object') {
    const banks = Array.isArray(presets.banks) ? presets.banks : [];
    const bankIds = new Set();
    const ranges = [];
    for (const [index, bank] of banks.entries()) {
      const path = `presets.banks.${index}`;
      const id = String(bank?.id ?? '').trim();
      if (!id) validation.push({ level: 'error', path: `${path}.id`, message: 'Preset bank id is required.' });
      else if (bankIds.has(id)) validation.push({ level: 'error', path: `${path}.id`, message: `Duplicate preset bank id "${id}".` });
      bankIds.add(id);
      if (!['factory', 'user'].includes(String(bank?.role ?? ''))) {
        validation.push({ level: 'error', path: `${path}.role`, message: 'Preset bank role must be "factory" or "user".' });
      }
      const startSlot = Number(bank?.startSlot);
      const slotCount = Number(bank?.slotCount);
      if (!Number.isInteger(startSlot) || startSlot < 0) validation.push({ level: 'error', path: `${path}.startSlot`, message: 'Preset bank needs an integer startSlot >= 0.' });
      if (!Number.isInteger(slotCount) || slotCount < 1) validation.push({ level: 'error', path: `${path}.slotCount`, message: 'Preset bank needs an integer slotCount >= 1.' });
      if (Number.isInteger(startSlot) && Number.isInteger(slotCount)) ranges.push({ id: id || `#${index}`, from: startSlot, to: startSlot + slotCount - 1 });
      if (Array.isArray(bank?.names) && Number.isInteger(slotCount) && bank.names.length > slotCount) {
        validation.push({ level: 'error', path: `${path}.names`, message: `Names catalog (${bank.names.length}) exceeds slotCount (${slotCount}).` });
      }
    }
    ranges.sort((a, b) => a.from - b.from);
    for (let index = 1; index < ranges.length; index += 1) {
      if (ranges[index].from <= ranges[index - 1].to) {
        validation.push({ level: 'error', path: 'presets.banks', message: `Preset banks "${ranges[index - 1].id}" and "${ranges[index].id}" have overlapping slot ranges.` });
      }
    }
    const recall = presets.recall;
    if (recall && typeof recall === 'object') {
      if (!['pc', 'bankPc', 'sysex'].includes(String(recall.kind ?? ''))) {
        validation.push({ level: 'error', path: 'presets.recall.kind', message: 'Preset recall kind must be pc, bankPc or sysex.' });
      }
      if (String(recall.kind ?? '') === 'sysex' && (!Array.isArray(recall.template) || recall.template.length === 0)) {
        validation.push({ level: 'error', path: 'presets.recall.template', message: 'SysEx preset recall requires a template.' });
      }
    }
    const nameRequestId = String(presets.nameRequest?.request ?? '').trim();
    if (nameRequestId && !requestIds.has(nameRequestId)) {
      validation.push({ level: 'error', path: 'presets.nameRequest.request', message: `Unknown preset name request "${nameRequestId}".` });
    }
  }

  for (const [index, parameter] of parameters.entries()) {
    const recipeId = String(parameter?.messageRecipe ?? '').trim();
    if (recipeId && !recipeIds.has(recipeId)) {
      validation.push({ level: 'error', path: `parameters.${index}.messageRecipe`, message: `Recipe "${recipeId}" does not exist.` });
    }
  }

  for (const [index, dump] of dumps.entries()) {
    const id = String(dump?.id ?? '').trim();
    if (!id) validation.push({ level: 'error', path: `dumpDefinitions.${index}.id`, message: 'Dump definition id is required.' });
    const mappings = Array.isArray(dump?.mappings) ? dump.mappings : [];
    // The JS and native parsers count collection members even when they carry
    // no mapped values (bulk headers, footers and parts without a layout).
    const collectionId = dump?.completion?.collectionId;
    if (mappings.length === 0 && !(typeof collectionId === 'string' && collectionId.trim())) {
      validation.push({ level: 'warning', path: `dumpDefinitions.${index}.mappings`, message: 'Dump definition has no mappings.' });
    }
    for (const [mappingIndex, mapping] of mappings.entries()) {
      const parameterId = String(mapping?.parameter ?? '').trim();
      if (!parameterIds.has(parameterId)) {
        validation.push({
          level: 'error',
          path: `dumpDefinitions.${index}.mappings.${mappingIndex}.parameter`,
          message: `Parameter "${parameterId}" does not exist.`,
        });
      }
      // A dump of records is read by key: each mapping names the record it reads.
      if (dump?.payload?.records && !(Number.isInteger(mapping?.record) && mapping.record >= 0)) {
        validation.push({
          level: 'error',
          path: `dumpDefinitions.${index}.mappings.${mappingIndex}.record`,
          message: 'A mapping of a dump of records names the record it reads.',
        });
      }
    }
  }

  for (const [index, test] of tests.entries()) {
    const kind = String(test?.kind ?? 'parameter');
    if (kind === 'request' || kind === 'identityRequest' || kind === 'identityReply' || kind === 'dumpParse') {
      if (!normalizeHex(test?.expectedHex) && (kind === 'request' || kind === 'identityRequest')) {
        validation.push({ level: 'error', path: `tests.${index}.expectedHex`, message: 'Expected hex is required.' });
      }
      if (kind === 'identityReply' && !normalizeHex(test?.inputHex)) {
        validation.push({ level: 'error', path: `tests.${index}.inputHex`, message: 'Identity reply input hex is required.' });
      }
      continue;
    }
    const parameterId = String(test?.parameter ?? '').trim();
    if (!parameterIds.has(parameterId)) validation.push({ level: 'error', path: `tests.${index}.parameter`, message: `Parameter "${parameterId}" does not exist.` });
    if (!normalizeHex(test?.expectedHex)) validation.push({ level: 'error', path: `tests.${index}.expectedHex`, message: 'Expected hex is required.' });
  }

  const ok = validation.every((item) => item.level !== 'error');
  return {
    profileId,
    detectedProfileId: profile.id ?? '',
    ok,
    error: ok ? '' : 'Validation failed',
    validation,
  };
}
