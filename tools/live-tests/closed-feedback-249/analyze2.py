# analyze2.py <run> <tag> : like analyze.py, but per parameter (cutoff and osc wave) rather than cutoff only
import sys, json
P='/tmp/claude-0/s/203001835780/scratchpad/r249'
run, tag = sys.argv[1], sys.argv[2]
allm=sorted((int(t),x.strip()) for t,x in (l.split(' ',1) for l in open(f'{P}/{run}/marks.txt')))
mine=[(t,x) for t,x in allm if x.startswith(tag+' ')]
log=open(f'{P}/{run}/hostage.log',errors='replace').readlines()
def ts(l):
    try: return int(l.split()[1].rstrip(':'))
    except: return None
inter=[l.split() for l in open(f'{P}/plugin-internal.log')]
for t0,x in mine:
    nxt=[t for t,_ in allm if t>t0]; t1=nxt[0] if nxt else t0+10000
    print(f'== {x[:120]}  [{t0}..{t1}]')
    hm=[(ts(l),l.strip()) for l in log if l.startswith('hookmidi ') and t0<=ts(l)<t1]
    tend=max([t for t,l in hm if l.endswith('end')], default=None)
    tstart=min([t for t,l in hm if 'start' in l], default=t0)
    if tend is None: tend=tstart
    outs=[(ts(l),l.split(':',1)[1].split()) for l in log if l.startswith('pluginout ') and t0<=ts(l)<t1]
    sx=[b for t,b in outs if b and b[0]=='f0']
    print(f'  injected: {tend-tstart} ms; plugin MIDI out: {len(outs)} msgs ({len(sx)} SysEx/DT1)')
    for t,b in outs[:4]: print('   out', t, ' '.join(b))
    fol=[p for p in inter if p[0] in('follow','fill') and t0<=int(p[1])<t1]
    byk={}
    for p in fol: byk.setdefault((p[0],p[7],p[-1]),[]).append(p)
    for (kind,key,out),ps in sorted(byk.items()):
        print(f'  plugin internal {kind} {key} {out}: {len(ps)}; last next {ps[-1][11]} at +{int(ps[-1][1])-tend} ms')
    w={}
    for l in log:
        if l.startswith('watch ') and t0<=ts(l)<t1:
            p=l.split(); w.setdefault(p[2],[]).append((int(p[1]),float(p[-1])))
    for n,vs in w.items(): print(f'  host watch {n}: {len(vs)} changes, last {vs[-1][1]:.6f} (x127={vs[-1][1]*127:.2f}) at +{vs[-1][0]-tend} ms')
    ev=[(ts(l),json.loads(l.split(' instrumentHostParamValues ',1)[1])) for l in log if l.startswith('ev ') and ' instrumentHostParamValues ' in l and t0<=ts(l)<t1]
    g=[(t,x['id'],x['phase']) for t,d in ev for x in d.get('gestures',[])]
    nb=sum(1 for x in g if x[2]=='begin'); ne=sum(1 for x in g if x[2]=='end')
    s=f'  page: {len(ev)} paramValues events, gestures begin {nb} end {ne}'
    if g: s+=f' (ids {sorted(set(x[1] for x in g))}), first at +{g[0][0]-tstart} ms, last ({g[-1][2]}) at +{g[-1][0]-tend} ms after inject end'
    print(s)
    last={}
    for t,d in ev:
        for c in d.get('changes',[]): last[c['id']]=(t,c)
    for i,(t,c) in last.items(): print(f'   change {i} idx {c.get("index")} value {c["value"]:.4f} text {c.get("text")} at +{t-tend} ms')
    for e in [l.strip()[:200] for l in log if ('instrumentHostError' in l or 'MIDI feedback' in l) and (ts(l) is None or t0<=ts(l)<t1)][:3]: print('  ERR', e)
