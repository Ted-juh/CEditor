import definitions from '../../../../shared/performanceCommands.json' with { type: 'json' };
export const performanceCommands = definitions;
const byId = new Map(definitions.map(action => [action.id, action]));

export function commandTargets(state, kind) {
  const { rack, performance } = state;
  const parts = rack.parts ?? [];
  const targets = (rows, key, fallback) => (rows ?? []).map((row, i) => ({
    id: row[key], label: row.name || row.pluginName || fallback + ' ' + (i + 1)
  }));
  switch (kind) {
    case 'part': case 'hardware':
      return parts.flatMap((part, i) => kind === 'hardware' && !part.hardware ? [] : [{
        id: part.partId, label: 'Part ' + (i + 1) + ' · ' + (part.name || part.pluginName || 'Empty')
      }]);
    case 'page': return targets(rack.pages, 'pageId', 'Page');
    case 'scene': return targets(performance.scenes, 'sceneId', 'Scene');
    case 'clip': return targets(performance.clips, 'clipId', 'Clip');
    case 'macro': return targets(rack.macros, 'macroId', 'Macro');
    case 'bus': return targets(rack.buses, 'busId', 'Bus');
    case 'return': return targets(rack.returns, 'returnId', 'Return');
    case 'effect': {
      const strips = [...parts, ...(rack.buses ?? []), ...(rack.returns ?? []),
        { name: 'Master', effects: rack.masterEffects }];
      return strips.flatMap(strip => targets(strip.effects, 'effectId', 'Effect').map(effect => ({
        ...effect, label: (strip.name || strip.pluginName || 'Strip') + ' · ' + effect.label
      })));
    }
    default: return [];
  }
}

export function performancePayload(id, target, value) {
  const action = byId.get(id);
  if (!action) return null;
  const payload = { cmd: action.cmd, ...action.defaults };
  if (action.target) {
    if (typeof target !== 'string' || !target) return null;
    payload[action.targetField] = target;
  }
  if (action.valueField) {
    if (!Number.isFinite(value) || value < action.min || value > action.max) return null;
    payload[action.valueField] = value * action.scale;
  }
  return payload;
}
