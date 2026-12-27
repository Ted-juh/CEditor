/**
 * What a MIDI message is, in words: the kind, the channel, and what its bytes say.
 *
 * INFOrmant's own, and pure, so it is tested without a window or a synth. It imports nothing:
 * INFOrmant's page must not pull CONspire's editor code into its bundle (test/informantPage.test.js).
 */

const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];

/** Middle C (60) is C3, as Roland, Yamaha and most DAWs name it. */
export function noteName(note) {
  return `${NOTE_NAMES[note % 12]}${Math.floor(note / 12) - 2}`;
}

const CONTROLLERS = {
  0: 'Bank Select (MSB)', 1: 'Modulation', 2: 'Breath', 4: 'Foot', 5: 'Portamento Time',
  6: 'Data Entry (MSB)', 7: 'Volume', 8: 'Balance', 10: 'Pan', 11: 'Expression',
  32: 'Bank Select (LSB)', 38: 'Data Entry (LSB)', 64: 'Sustain', 65: 'Portamento',
  66: 'Sostenuto', 67: 'Soft Pedal', 71: 'Resonance', 72: 'Release', 73: 'Attack', 74: 'Cutoff',
  84: 'Portamento Control', 91: 'Reverb', 93: 'Chorus', 96: 'Data Increment', 97: 'Data Decrement',
  98: 'NRPN (LSB)', 99: 'NRPN (MSB)', 100: 'RPN (LSB)', 101: 'RPN (MSB)',
  120: 'All Sound Off', 121: 'Reset All Controllers', 122: 'Local Control', 123: 'All Notes Off',
  124: 'Omni Off', 125: 'Omni On', 126: 'Mono On', 127: 'Poly On',
};

/** The makers seen most on synths. One byte, or 00 and two more. */
const MANUFACTURERS = {
  '01': 'Sequential', '04': 'Moog', '06': 'Lexicon', '07': 'Kurzweil', '0F': 'Ensoniq', '10': 'Oberheim',
  '18': 'E-mu', '3E': 'Waldorf', '40': 'Kawai', '41': 'Roland', '42': 'Korg', '43': 'Yamaha', '44': 'Casio',
  '47': 'Akai', '7D': 'Non-commercial', '7E': 'Universal (non-real-time)', '7F': 'Universal (real-time)',
  '00 20 29': 'Novation', '00 20 32': 'Behringer', '00 20 3C': 'Elektron', '00 20 6B': 'Arturia',
  '00 21 1D': 'Expressive E', '00 01 05': 'Teenage Engineering', '00 20 33': 'Access',
  '00 00 0E': 'Alesis', '00 20 13': 'Kenton', '00 21 27': 'Dreadbox', '00 00 66': 'Mackie',
  '00 21 09': 'Native Instruments', '00 00 1A': 'Allen & Heath', '00 21 16': 'Nord (Clavia)',
};

const SYSTEM = {
  0xf1: 'MTC Quarter Frame', 0xf2: 'Song Position', 0xf3: 'Song Select', 0xf6: 'Tune Request',
  0xf8: 'Clock', 0xfa: 'Start', 0xfb: 'Continue', 0xfc: 'Stop', 0xfe: 'Active Sensing', 0xff: 'Reset',
};

const hex2 = (b) => b.toString(16).toUpperCase().padStart(2, '0');

/** "90 3C 64" -> [0x90, 0x3c, 0x64]; anything that is not a byte is left out. */
export function parseHex(hex) {
  return String(hex ?? '')
    .trim()
    .split(/\s+/)
    .filter((part) => /^[0-9a-fA-F]{2}$/.test(part))
    .map((part) => parseInt(part, 16));
}

export function manufacturerOf(bytes) {
  if (bytes.length < 2) return '';
  if (bytes[1] !== 0) return MANUFACTURERS[hex2(bytes[1])] ?? `maker ${hex2(bytes[1])}`;
  if (bytes.length < 4) return '';
  const id = [0, bytes[2], bytes[3]].map(hex2).join(' ');
  return MANUFACTURERS[id] ?? `maker ${id}`;
}

/**
 * @param {number[]} bytes the message as received (a long SysEx may be cut: see `length`)
 * @param {number} [length] how many bytes it really had
 * @returns {{ kind: string, channel: number|null, detail: string }}
 */
export function describeMidi(bytes, length = bytes.length) {
  if (!bytes.length) return { kind: 'Empty', channel: null, detail: '' };
  const status = bytes[0];
  const d1 = bytes[1] ?? 0;
  const d2 = bytes[2] ?? 0;

  if (status < 0x80) return { kind: 'Data (no status)', channel: null, detail: `${bytes.length} bytes` };

  if (status < 0xf0) {
    const channel = (status & 0x0f) + 1;
    switch (status & 0xf0) {
      case 0x90:
        if (d2 === 0) return { kind: 'Note Off', channel, detail: `${noteName(d1)} (${d1}), velocity 0` };
        return { kind: 'Note On', channel, detail: `${noteName(d1)} (${d1}), velocity ${d2}` };
      case 0x80:
        return { kind: 'Note Off', channel, detail: `${noteName(d1)} (${d1}), velocity ${d2}` };
      case 0xa0:
        return { kind: 'Poly Pressure', channel, detail: `${noteName(d1)} (${d1}), ${d2}` };
      case 0xb0: {
        const name = CONTROLLERS[d1];
        return { kind: 'Control Change', channel, detail: `CC ${d1}${name ? ` ${name}` : ''} = ${d2}` };
      }
      case 0xc0:
        return { kind: 'Program Change', channel, detail: `program ${d1 + 1} (${d1})` };
      case 0xd0:
        return { kind: 'Channel Pressure', channel, detail: `${d1}` };
      case 0xe0: {
        const value = ((d2 << 7) | d1) - 8192;
        return { kind: 'Pitch Bend', channel, detail: `${value > 0 ? '+' : ''}${value}` };
      }
    }
  }

  if (status === 0xf0) {
    const maker = manufacturerOf(bytes);
    const ended = bytes[bytes.length - 1] === 0xf7 || length > bytes.length;
    return {
      kind: 'SysEx',
      channel: null,
      detail: `${maker ? `${maker}, ` : ''}${length} bytes${ended ? '' : ' (no F7 at the end)'}`,
    };
  }

  if (status === 0xf2) return { kind: SYSTEM[status], channel: null, detail: `${(d2 << 7) | d1} sixteenths` };
  if (status === 0xf3) return { kind: SYSTEM[status], channel: null, detail: `song ${d1}` };
  if (status === 0xf1) return { kind: SYSTEM[status], channel: null, detail: `piece ${d1 >> 4}, value ${d1 & 15}` };
  return { kind: SYSTEM[status] ?? `System ${hex2(status)}`, channel: null, detail: '' };
}

/** Milliseconds since INFOrmant started, as the list shows them: "12.345 s". */
export function formatTime(millis) {
  return `${(Math.max(0, Number(millis) || 0) / 1000).toFixed(3)} s`;
}

/** How many rows the list keeps; older ones are dropped from the top. */
export const ROW_LIMIT = 5000;

/**
 * The rows after a batch from the program. Rows carry a running number, so the list can key them
 * and a paused view can say how many arrived since. Pure: returns new arrays, changes nothing.
 *
 * `nameOf(bytes, port)`, when given, says what the message means to the synth on that input, from
 * its device profile (shared/profileNames.js): `{ name, value }`, `{ plumbing: true }` for a CC that only
 * chose an NRPN, or null. A SysEx cut short is not named: half a message names nothing reliably.
 */
export function appendBatch(rows, batch, nextNumber, portNames = {}, nameOf = null) {
  const messages = Array.isArray(batch?.messages) ? batch.messages : [];
  if (!messages.length) return { rows, nextNumber };
  let number = nextNumber;
  const added = messages.map((m) => {
    const bytes = parseHex(m.hex);
    const length = Number(m.length) || bytes.length;
    const named = nameOf && length === bytes.length ? nameOf(bytes, m.port) : null;
    return {
      number: number++,
      port: m.port,
      portName: portNames[m.port] ?? `port ${m.port}`,
      t: Number(m.t) || 0,
      hex: m.hex,
      ...(m.capture ? { capture: m.capture } : {}),
      length,
      ...describeMidi(bytes, length),
      parameter: named?.name ? (named.value ? `${named.name} = ${named.value}` : named.name) : '',
      plumbing: named?.plumbing === true,
    };
  });
  const all = rows.concat(added);
  return { rows: all.length > ROW_LIMIT ? all.slice(-ROW_LIMIT) : all, nextNumber: number };
}

/** Rows whose words or bytes hold the text, in any case. Empty text keeps every row. */
export function filterRows(rows, text) {
  const needle = String(text ?? '').trim().toLowerCase();
  if (!needle) return rows;
  return rows.filter((r) =>
    `${r.kind} ${r.detail} ${r.parameter ?? ''} ${r.hex} ${r.portName} ${r.channel ?? ''}`.toLowerCase().includes(needle));
}
