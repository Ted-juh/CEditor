// The first matching reason follows the signal from the MIDI input to the mixer.
export function rackNoteStatus(part, hit, soloActive = false) {
  if (!part.enabled) return 'Off';
  if (part.midiSourcePartId) return 'Fed by another part';
  if (part.channel && part.channel !== hit.channel) return 'Other channel';
  if (hit.note < part.keyLow || hit.note > part.keyHigh) return 'Outside key range';
  if (hit.velocity < part.velocityLow) return 'Too soft';
  if (hit.velocity > part.velocityHigh) return 'Too hard';
  if (part.mute) return 'Muted';
  if (soloActive && !part.solo) return 'Another part is solo';
  if (!part.hasInstrument && !part.hardware) return 'No instrument';
  return 'Sounding';
}
