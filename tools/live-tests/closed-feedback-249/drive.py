import json, sys, time, subprocess, os, re
P='/tmp/claude-0/s/203001835780/scratchpad/r249'
RUN=os.environ.get('RUN','h1')
CMDS=f'{P}/{RUN}/cmds.txt'; LOG=f'{P}/{RUN}/hostage.log'
CE={'vst3':'VST3-Roland GAIA SH-01-3aea105d85426e6e-8acc4087',
    'clap':'CLAP-org.conspire.panel.61316137633365302d356632312d346238652d396434342d366361306632623731653933',
    'lv2':'LV2-urn:conspire:org.conspire.panel.61316137633365302d356632312d346238652d396434342d366361306632623731653933'}
CE.update(json.load(open(f'{P}/ids.json'))['ce']) if os.path.exists(f'{P}/ids.json') else None
PARAM=json.load(open(f'{P}/ids.json'))['param'] if os.path.exists(f'{P}/ids.json') else {}
def now(): return int(time.time()*1000)
def cmd(o):
    with open(CMDS,'a') as f: f.write(json.dumps(o)+'\n')
def mark(text):
    print(now(), 'MARK', text, flush=True); open(f'{P}/{RUN}/marks.txt','a').write(f'{now()} {text}\n')
def dump(name):
    path=f'{P}/{RUN}/dump-{name}.txt'
    if os.path.exists(path): os.remove(path)
    cmd({'hookDump':path})
    for _ in range(100):
        time.sleep(0.1)
        if os.path.exists(path) and os.path.getsize(path)>0: time.sleep(0.2); return path
    return path
def state(name):
    for l in open(dump(name)):
        n,v=l.split('\t',1)
        if n=='instrumentHostState': return json.loads(v)
def shot(name, crop=None):
    out=f'{P}/{name}.png'
    env=dict(os.environ, DISPLAY=':92')
    if crop: subprocess.run(['import','-window','root','-crop',crop,'+repage',out],env=env)
    else: subprocess.run(['import','-window','root',out],env=env)
    print(now(),'SHOT',out, flush=True)
def cc(value, ch=1, ctl=102): return [0xB0|(ch-1), ctl, value]
def midi(msgs, interval=0):
    cmd({'cmd':'hookMidi','messages':msgs,'intervalMs':interval})
