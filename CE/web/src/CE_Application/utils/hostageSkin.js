import palettes from '../../../../shared/hostagePalettes.json' with {type:'json'};
export { palettes };

function luminance(hex) {
  const [r,g,b] = hex.slice(1).match(/../g).map(pair => parseInt(pair,16)/255)
    .map(v => v <= 0.04045 ? v/12.92 : ((v+0.055)/1.055)**2.4);
  return r*0.2126 + g*0.7152 + b*0.0722;
}
export function contrast(a,b) {
  const x=luminance(a), y=luminance(b);
  return (Math.max(x,y)+0.05)/(Math.min(x,y)+0.05);
}
export function contrastIssues(p) {
  return [['text','bg'],['text','card'],['on','bg']].filter(([a,b]) => contrast(p[a],p[b]) < 4.5);
}
export function filledText(p, role) {
  return contrast(p.bg,p[role]) > contrast(p.text,p[role]) ? p.bg : p.text;
}
export function skinStyle(index, stage = false) {
  const p = palettes[index];
  if (!p || index === 0) return '';
  const light = luminance(p.bg) > 0.45;
  const danger = contrast('#942e34',p.card) > contrast('#f0a2a6',p.card) ? '#942e34' : '#f0a2a6';
  const host = {
    danger,'danger-line':danger,'danger-surface':`color-mix(in srgb, ${danger} 12%, ${p.card})`,
    bg:p.bg, 'bg-deep':p.bg, surface:p.card, 'surface-raised':p.raised, 'surface-hover':p.gridS, field:p.bg,
    line:p.gridS, 'line-soft':p.grid, 'line-strong':p.label, text:p.text,
    'text-soft':p.label,'text-dim':p.dim,'text-faint':p.foot, accent:p.primary,
    'accent-strong':p.primary,'accent-surface':`color-mix(in srgb, ${p.primary} 17%, ${p.card})`,
    active:p.on,'active-surface':`color-mix(in srgb, ${p.on} 14%, ${p.card})`,
    pending:p.warn,'pending-surface':`color-mix(in srgb, ${p.warn} 14%, ${p.card})`,'radius-control':p.radius+'px','radius-panel':p.radius+'px'
  };
  const live = {
    bg:p.bg,panel:p.card,raised:p.raised,field:p.bg,line:p.gridS,'line-soft':p.grid,
    'line-strong':p.label,text:p.text,soft:p.label,dim:p.dim,now:p.on,'now-surface':p.raised,
    'now-deep':p.gridS,next:p.primary,'next-surface':p.raised,live:p.on,'live-ink':filledText(p,'on'),beat:p.loud,
    connected:contrast('#117a3c',p.card)>contrast('#58d68d',p.card)?'#117a3c':'#58d68d',warn:p.warn,
    'warn-text':p.warn,'warn-surface':p.card
  };
  const css = Object.entries(stage ? live : host).map(([k,v]) => '--'+(stage?'stage':'host')+'-'+k+':'+v);
  for (const [role, value] of Object.entries(p))
    if (/^#[\da-f]{6}$/i.test(value)) css.push('--skin-'+role+':'+value);
  css.push('--skin-loud-ink:' + filledText(p, 'loud'));
  css.push('--skin-on-ink:' + filledText(p, 'on'));
  css.push('--skin-primary-ink:' + filledText(p, 'primary'));
  css.push('color-scheme:' + (light?'light':'dark'));
  return css.join(';');
}
