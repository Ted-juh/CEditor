// These channels are calculated from the grid. Neither scripts nor the DAW can set them.
const ARP_DERIVED = new Set(['arpPattern', 'arpCurrentStep', 'arpStepCount', 'arpGate', 'arpNote', 'arpVelocity']);

export function isGridOutput(control, leaf) {
  return ARP_DERIVED.has(leaf) && control?._children?.Designer?.arpeggiator?.enabled === true;
}
