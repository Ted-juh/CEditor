// The split key is the first note of the upper zone. Preserve every unrelated zone.
export function rackPlacement(parts, key, category, layerId = '', flip = false) {
  if (!Number.isInteger(key) || key < 0 || key > 127) return null;
  parts = parts.filter(part => !part.liveInput);
  const presetIsPad = /\bpads?\b/i.test(category);
  const presetIsBass = /\bbass\b/i.test(category);
  const covers = p => p.keyLow <= key && p.keyHigh >= key;
  const layer = layerId ? parts.find(p => p.partId === layerId)
    : presetIsPad && !flip ? parts.find(covers) : null;
  if (layerId && !layer) return null;
  if (layer) return {low:layer.keyLow, high:layer.keyHigh, layerId:layer.partId, changes:[]};
  const lower = presetIsBass !== (flip && !presetIsPad);
  const low = lower ? 0 : key;
  const high = lower ? key - 1 : 127;
  if (high < low) return null;
  const changes = [];
  for (const part of parts) {
    if (part.keyLow > high || part.keyHigh < low) continue;
    const nextLow = lower ? key : part.keyLow;
    const nextHigh = lower ? part.keyHigh : key - 1;
    // A rack zone cannot express an empty range. Let the player choose another split or layer.
    if (nextLow > nextHigh) return null;
    changes.push({id:part.partId, beforeLow:part.keyLow, beforeHigh:part.keyHigh, low:nextLow, high:nextHigh});
  }
  return {low, high, changes};
}

export function applyRackPlacement(parts, target, plan) {
  if (!plan) return;
  if (plan.beforePartId) {
    const targetIndex = parts.indexOf(target);
    if (targetIndex >= 0 && parts.some(p => p.partId === plan.beforePartId)) {
      parts.splice(targetIndex,1);
      parts.splice(parts.findIndex(p => p.partId === plan.beforePartId),0,target);
    }
    return;
  }
  target.keyLow = plan.low;
  target.keyHigh = plan.high;
  for (const change of plan.changes) {
    const part = parts.find(p => p.partId === change.id);
    if (part) Object.assign(part, {keyLow:change.low, keyHigh:change.high});
  }
}
