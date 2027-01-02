// A small MIDI monitor for the site: shows what a connected MIDI device sends.
// Uses the browser's Web MIDI API (Chrome, Edge, Firefox). Nothing leaves the page.
//
//   const mon = createMidiMonitor({ onMessage(msg), onState(state) });
//   mon.connect();   // asks the browser for MIDI access (needs a click)
//   mon.demo();      // plays example messages, marked msg.example = true
//   mon.stop();
//
// msg   = { time: 'mm:ss.mmm', port, channel (1-16 or null), type, detail, hex, example }
// state = 'idle' | 'asking' | 'listening' | 'no-devices' | 'denied' | 'unsupported' | 'demo'

const NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
export const noteName = (n) => NOTES[n % 12] + (Math.floor(n / 12) - 1);   // 60 = C4
const hex = (bytes) => Array.from(bytes, (b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' ');

export function describe(bytes) {
  const [status, d1 = 0, d2 = 0] = bytes;
  if (status === 0xf0) return { channel: null, type: 'SysEx', detail: `${bytes.length} bytes` };
  if (status >= 0xf8) {
    const names = { 0xf8: 'Clock', 0xfa: 'Start', 0xfb: 'Continue', 0xfc: 'Stop', 0xfe: 'Active sensing', 0xff: 'Reset' };
    return { channel: null, type: names[status] || 'Real-time', detail: '' };
  }
  if (status >= 0xf0) return { channel: null, type: 'System', detail: '' };
  const channel = (status & 0x0f) + 1;
  switch (status & 0xf0) {
    case 0x90: return d2 === 0
      ? { channel, type: 'Note off', detail: noteName(d1) }
      : { channel, type: 'Note on', detail: `${noteName(d1)}, velocity ${d2}` };
    case 0x80: return { channel, type: 'Note off', detail: noteName(d1) };
    case 0xa0: return { channel, type: 'Key pressure', detail: `${noteName(d1)}, ${d2}` };
    case 0xb0: return { channel, type: 'Control change', detail: `CC ${d1} = ${d2}` };
    case 0xc0: return { channel, type: 'Program change', detail: `program ${d1 + 1}` };
    case 0xd0: return { channel, type: 'Channel pressure', detail: `${d1}` };
    case 0xe0: return { channel, type: 'Pitch bend', detail: `${((d2 << 7) | d1) - 8192}` };
  }
  return { channel: null, type: 'Unknown', detail: '' };
}

// Example messages for when no device is connected. The SysEx line is the one a
// Roland GAIA SH-01 gets for filter cutoff = 64.
const EXAMPLE = [
  [0x90, 60, 96], [0xb0, 74, 38], [0xb0, 74, 52], [0xb0, 74, 71], [0x80, 60, 0],
  [0x90, 64, 88], [0xe0, 0x00, 0x48], [0xe0, 0x00, 0x40], [0x80, 64, 0],
  [0xc0, 11], [0xf0, 0x41, 0x10, 0x00, 0x00, 0x41, 0x12, 0x10, 0x00, 0x01, 0x0c, 0x40, 0x23, 0xf7],
  [0x90, 55, 101], [0xb0, 1, 24], [0xb0, 1, 57], [0x80, 55, 0],
];

export function createMidiMonitor({ onMessage = () => {}, onState = () => {} } = {}) {
  const t0 = performance.now();
  let access = null, timer = null, i = 0;
  const stamp = () => {
    const ms = Math.floor(performance.now() - t0);
    const p = (n, w) => String(n).padStart(w, '0');
    return `${p(Math.floor(ms / 60000), 2)}:${p(Math.floor(ms / 1000) % 60, 2)}.${p(ms % 1000, 3)}`;
  };
  const emit = (bytes, port, example) => {
    if (bytes[0] === 0xf8 || bytes[0] === 0xfe) return;            // clock and active sensing flood the list
    onMessage({ time: stamp(), port, hex: hex(bytes), example, ...describe(bytes) });
  };
  const stopDemo = () => { clearInterval(timer); timer = null; };
  const hook = () => {
    let n = 0;
    access.inputs.forEach((input) => { n++; input.onmidimessage = (e) => { stopDemo(); emit(e.data, input.name, false); }; });
    onState(n ? 'listening' : 'no-devices');
  };
  return {
    async connect() {
      if (!navigator.requestMIDIAccess) return onState('unsupported');
      onState('asking');
      try { access = await navigator.requestMIDIAccess({ sysex: true }); }
      catch { try { access = await navigator.requestMIDIAccess(); } catch { return onState('denied'); } }
      stopDemo(); hook(); access.onstatechange = hook;
    },
    demo(everyMs = 900) {
      if (timer) return;
      onState('demo');
      timer = setInterval(() => emit(EXAMPLE[i++ % EXAMPLE.length], 'Example synth', true), everyMs);
    },
    stop() { stopDemo(); if (access) access.inputs.forEach((p) => { p.onmidimessage = null; }); onState('idle'); },
  };
}
