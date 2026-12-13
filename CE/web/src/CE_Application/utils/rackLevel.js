// Use measured preset peaks and current fader gains. A zero fader represents silence.
export function evenLevel(part, rack) {
  const audible = p => p.enabled && !p.mute && p.volume > 0 && p.measuredPeak > 0;
  if (!audible(part)) return null;
  const levels = rack.filter(p => p.partId !== part.partId && audible(p))
    .map(p => 20 * Math.log10(p.measuredPeak * p.volume)).sort((a,b) => a-b);
  if (!levels.length) return null;
  const middle = Math.floor(levels.length / 2);
  const reference = levels.length % 2 ? levels[middle] : (levels[middle-1] + levels[middle]) / 2;
  const difference = reference - 20 * Math.log10(part.measuredPeak * part.volume);
  if (Math.abs(difference) <= 6) return null;
  const gain = Math.min(2, part.volume * Math.pow(10, difference / 20));
  return Math.abs(gain - part.volume) < 0.00001 ? null : {gain, db:20*Math.log10(gain/part.volume)};
}
