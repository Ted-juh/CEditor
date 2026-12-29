# timeline.py <run> <format> [cutoffParamId]: marks, injected MIDI, host watch, plug-in internal, plug-in MIDI out,
# page param events (cutoff changes + all gestures), editor open/close
import sys, json
P='/tmp/claude-0/s/203001835780/scratchpad/r249'
run, F = sys.argv[1], sys.argv[2]
CUT = sys.argv[3] if len(sys.argv) > 3 else '1742669630'
ev = []
marks = [l.split(' ', 1) for l in open(f'{P}/{run}/marks.txt')]
mine = [(int(t), x.strip()) for t, x in marks if x.startswith(F + ' ')]
t0 = mine[0][0]; t1 = mine[-1][0] + 1500
others = [int(t) for t, x in marks if int(t) > mine[-1][0] and not x.startswith(F + ' ')]
for t, x in mine: ev.append((t, 'MARK ' + x))
for l in open(f'{P}/{run}/hostage.log', errors='replace'):
    p = l.split()
    if not p: continue
    try:
        if p[0] in ('watch', 'hookmidi', 'pluginout'): ev.append((int(p[1]), 'host-' + l.strip() if p[0]=='watch' else l.strip()))
        elif p[0] == 'hook' and ('Editor' in l or 'loadInstrument' in l or 'setParameter' in l): ev.append((int(p[1].rstrip(':')), l.strip()[:140]))
        elif p[0] == 'ev' and p[2] == 'instrumentHostParamValues':
            d = json.loads(l.split(' instrumentHostParamValues ', 1)[1])
            ch = [(c['id'], round(c['value'], 4), c.get('text')) for c in d.get('changes', []) if c['id'] == CUT]
            g = [(x['id'], x['phase']) for x in d.get('gestures', [])]
            if ch or g: ev.append((int(p[1]), f'page paramValues cutoff={ch} gestures={g}'))
        elif p[0] == 'ev' and p[2] in ('instrumentHostError',): ev.append((int(p[1]), l.strip()[:200]))
        elif 'editor window' in l or 'MIDI feedback' in l: ev.append((0, l.strip()))
    except Exception as e: pass
for l in open(f'{P}/plugin-internal.log'):
    p = l.split()
    ev.append((int(p[1]), 'plugin-internal ' + ' '.join(p[2:])))
ev.sort()
for t, x in ev:
    if t0 <= t <= t1: print(t, f'+{t - t0:>6}', x[:220])
