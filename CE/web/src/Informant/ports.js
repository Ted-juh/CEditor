/**
 * Which row of the inputs list is which. A port listed now has a handle from the program, unique
 * among the ports listed: two programs' ports both called "out" (ALSA does that) are two rows.
 * A remembered input that is not here has no handle and is named by its three names.
 */
export function portKey(port) {
  if (port?.handle) return `live:${port.handle}`;
  return `absent:${port?.deviceName ?? ''}\n${port?.portName ?? ''}\n${port?.displayName ?? ''}`;
}

/**
 * The words to show at the top after a tick, if any. An error about a listed port shows on its
 * row; one about a port that has gone (the list was stale) has no row, so it shows at the top.
 */
export function tickMessage(answer) {
  const error = answer?.error;
  if (!error) return '';
  return (answer.ports ?? []).some((p) => p.error === error) ? '' : error;
}

/** The output the person picked, from the program's state, or null. */
export function chosenOutput(state) {
  return (state?.outputs ?? []).find((o) => o.chosen) ?? null;
}

/** What to say under the output picker: open, waited for, or why it is not open. */
export function outputStatus(output) {
  if (!output) return { text: 'Nothing is sent. Pick an output to pass MIDI on, or to send.', ok: false };
  if (output.open) return { text: 'open', ok: true };
  if (output.error) return { text: output.error, ok: false, error: true };
  if (!output.present) return { text: 'not connected; opens when it is', ok: false };
  return { text: 'not open', ok: false };
}

/** The bytes of a test note: middle C, then its release. */
export const testNote = { on: [0x90, 60, 100], off: [0x80, 60, 0] };
