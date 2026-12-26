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
