export const groups = ['A · Controls', 'B · Rack', 'C · Play', 'D · Tools'];
const builtins = [
  [['rack','Rack'],['presets','Browse'],['meters','Mixer'],['eq','Master EQ'],['chain','Chain']],
  [['live','Live / Arp'],['performance','Clips & Scenes'],['cue','Cue'],['layers','Layers'],['practice','Practice']],
  [['soundcheck','Soundcheck'],['discover','Discover'],['changes','Changes'],['lineCheck','Line check']],
];
export function controllerPages(state) {
  const rows = new Map();
  function add(id, name, group, shortcut, sequential, locked = false) {
    rows.set(id, {id, name, group, shortcut, sequential, locked});
  }
  state.rack.pages.forEach((p,i) => add(p.pageId,p.name,0,i,true));
  const setlists = state.licence?.features?.find(f => f.feature === 'scenesAndSetlists')?.allowed !== false;
  builtins.forEach((entries,g) => entries.forEach(([id,name],i) =>
    add(id,name,g+1,i,['rack','eq','performance'].includes(id) || !!state.surfacePages?.[id],
      !setlists && ['cue','soundcheck'].includes(id))));
  const result = [];
  for (const saved of state.rack.controllerNavigation ?? []) {
    const d = rows.get(saved.id);
    if (!d) continue;
    result.push({...d, shortcut:saved.shortcut, sequential:saved.sequential});
    rows.delete(d.id);
  }
  for (const d of rows.values()) {
    while (d.shortcut < 1000 && (result.some(r => r.group === d.group && r.shortcut === d.shortcut)
      || (d.group === 0 && state.rack.shortcutBanks?.some(b => b.index === Math.floor(d.shortcut/5))))) d.shortcut++;
    if (d.shortcut >= 1000) d.shortcut = -1;
    result.push(d);
  }
  return result.sort((a,b) => a.group-b.group);
}
