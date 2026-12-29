# analyze.py <run> <tag> : per marked step of <tag>, counts from hostage.log and plugin-internal.log
import sys, json, re
P='/tmp/claude-0/s/203001835780/scratchpad/r249'
run, tag = sys.argv[1], sys.argv[2]
marks=[(int(t),x.strip()) for t,x in (l.split(' ',1) for l in open(f'{P}/{run}/marks.txt'))]
allm=sorted(marks)
mine=[(t,x) for t,x in allm if x.startswith(tag+' ')]
log=[l for l in open(f'{P}/{run}/hostage.log',errors='replace')]
def ts(l):
    p=l.split()
    try: return int(p[1].rstrip(':'))
    except: return None
inter=[l.split() for l in open(f'{P}/plugin-internal.log')]
for k,(t0,x) in enumerate(mine):
    nxt=[t for t,_ in allm if t>t0]; t1=nxt[0] if nxt else t0+10000
    print(f'== {x[:110]}  [{t0}..{t1}]')
    hm=[(ts(l),l.strip()) for l in log if l.startswith('hookmidi ') and t0<=ts(l)<t1]
    tend=None
    for t,l in hm:
        if l.endswith('end'): tend=t
    tstart=[t for t,l in hm if 'start' in l]
    tstart=tstart[0] if tstart else t0
    if tend is None: tend=tstart
    outs=[(ts(l),l.split(':',1)[1].split()) for l in log if l.startswith('pluginout ') and t0<=ts(l)<t1]
    dt1=[(t,b) for t,b in outs if b[:2]==['f0','41'] and len(b)>6 and b[6]=='12']
    other=[(t,b) for t,b in outs if (t,b) not in dt1]
    print(f'  injected: start {tstart} end {tend} ({tend-tstart} ms)')
    print(f'  plugin MIDI out: {len(dt1)} DT1, {len(other)} other' + (f'; DT1 values {[int(b[11],16) for t,b in dt1][:12]}{"..." if len(dt1)>12 else ""} last at +{dt1[-1][0]-tend} ms after burst end' if dt1 else ''))
    for t,b in other[:5]: print('   other out', t, ' '.join(b))
    fol=[p for p in inter if p[0] in('follow','fill') and t0<=int(p[1])<t1]
    app=[p for p in fol if p[-1]=='applied']
    sk={}
    for p in fol:
        if p[-1]!='applied': sk[p[-1]]=sk.get(p[-1],0)+1
    cut=[p for p in app if p[7]=='tone1_filter_cutoff' or p[5]=='28']
    print(f'  plugin internal: {len(app)} applied ({len(cut)} cutoff), skipped {sk}' + (f'; last cutoff {cut[-1][11]} at +{int(cut[-1][1])-tend} ms' if cut else ''))
    w=[(ts(l),l.split()[-1]) for l in log if l.startswith('watch ') and 'tone1_filter_cutoff' in l and t0<=ts(l)<t1]
    if w: print(f'  host watch: {len(w)} changes, last {float(w[-1][1])*127:.2f} (x127) at +{w[-1][0]-tend} ms')
    ev=[]
    for l in log:
        if l.startswith('ev ') and ' instrumentHostParamValues ' in l:
            t=ts(l)
            if t0<=t<t1: ev.append((t,json.loads(l.split(' instrumentHostParamValues ',1)[1])))
    g=[(t,x['id'],x['phase']) for t,d in ev for x in d.get('gestures',[])]
    nb=sum(1 for x in g if x[2]=='begin'); ne=sum(1 for x in g if x[2]=='end')
    cc=[(t,c) for t,d in ev for c in d.get('changes',[]) if c.get('index')==28]
    allids={c['id'] for t,d in ev for c in d.get('changes',[])}
    s=f'  page: {len(ev)} paramValues events, {len(allids)} params changed, gestures begin {nb} end {ne}'
    if g: s+=f', first at +{g[0][0]-tstart} ms from burst start, last ({g[-1][2]}) at +{g[-1][0]-tend} ms after burst end'
    if cc: s+=f'; cutoff last value {cc[-1][1]["value"]:.4f} text {cc[-1][1].get("text")} at +{cc[-1][0]-tend} ms'
    print(s)
    errs=[l.strip()[:200] for l in log if ('instrumentHostError' in l or 'MIDI feedback' in l) and (ts(l) is None or t0<=ts(l)<t1)]
    for e in errs[:3]: print('  ERR', e)
