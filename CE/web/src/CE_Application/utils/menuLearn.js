// menuLearn.js — "MIDI learn" from a control's own menu (utils/menuModel.js, action 'learn').
//
// The person at the panel picks the row, moves a knob on a controller, and from then on that
// controller moves the control. It is theirs, not the author's: nothing is written to the document,
// and it lasts as long as the panel is open. A binding the AUTHOR makes is a device binding, and
// the editor's own Learn (stores/midiLearnTap.js) is how one of those is made.
//
// Pure: the surface says what a control's range and rows are, and writes the value.

/** A controller message as hex ("B0 4A 40") -> { channel 0..15, cc, value }, else null. */
export function ccFromHex(hex) {
  const bytes = String(hex ?? '').trim().split(/\s+/).filter(Boolean).map((part) => parseInt(part, 16));
  if (bytes.length !== 3 || bytes.some((byte) => !Number.isInteger(byte) || byte < 0 || byte > 255)) return null;
  if ((bytes[0] & 0xf0) !== 0xb0 || bytes[1] > 127 || bytes[2] > 127) return null;
  return { channel: bytes[0] & 0x0f, cc: bytes[1], value: bytes[2] };
}

/**
 * What a controller's 0..127 is to a control: a place in its range, snapped to its step; one of
 * its value rows, the 128 shared out evenly; or, with neither, off below the middle and on above.
 */
export function learnedValue(value7, { range = null, choices = [] } = {}) {
  const v = Math.max(0, Math.min(127, Number(value7) || 0));
  if (range && Number.isFinite(range.min) && Number.isFinite(range.max)) {
    let out = range.min + ((range.max - range.min) * v) / 127;
    if (range.step > 0) out = range.min + Math.round((out - range.min) / range.step) * range.step;
    // The sum of steps is not exact in binary; twelve places is past any step a panel has.
    return Math.max(Math.min(range.min, range.max), Math.min(Math.max(range.min, range.max), Number(out.toFixed(12))));
  }
  const rows = (choices ?? []).filter((choice) => choice?.enabled !== false);
  if (rows.length) return rows[Math.min(rows.length - 1, Math.floor((v * rows.length) / 128))].value;
  return v >= 64 ? 1 : 0;
}

/** How a learned controller reads in a row's hint: "CC 74", with the channel when it is not 1. */
export const learnedLabel = (link) => (link ? `CC ${link.cc}${link.channel ? ` ch ${link.channel + 1}` : ''}` : '');

/**
 * The learned controllers of one panel while it is open.
 *
 *   learn(name)    wait for the next controller; it will move `name`
 *   cancel()       stop waiting
 *   forget(name)   the control follows no controller
 *   learnedOf(name), learning()
 *   hear(cc)       a controller moved: { learned: name, link } when it was the one being waited
 *                  for, else { moves: [names] } for the controls that follow it
 */
export function createMenuLearn() {
  const links = new Map();   // control name -> { cc, channel }
  let waitingFor = '';
  return {
    learn(name) { waitingFor = String(name ?? ''); return waitingFor !== ''; },
    cancel() { const was = waitingFor; waitingFor = ''; return was; },
    forget(name) { return links.delete(String(name ?? '')); },
    learnedOf(name) { return links.get(String(name ?? '')) ?? null; },
    learning() { return waitingFor; },
    hear(message) {
      if (!message) return { moves: [] };
      if (waitingFor) {
        const name = waitingFor;
        waitingFor = '';
        const link = { cc: message.cc, channel: message.channel };
        links.set(name, link);
        return { learned: name, link, moves: [] };
      }
      const moves = [];
      for (const [name, link] of links) if (link.cc === message.cc && link.channel === message.channel) moves.push(name);
      return { moves };
    },
  };
}
