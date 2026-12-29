import sys, json; sys.path.insert(0,'/tmp/claude-0/s/203001835780/scratchpad/r249')
from drive import *
F=sys.argv[1]; pid=sys.argv[2]; T=sys.argv[3] if len(sys.argv)>3 else F
C='300x120+880+225'
def reveal(): subprocess.run([P+'/reveal.sh'])
prof=json.load(open(P+'/home/.clap/Roland GAIA SH-01/profiles.json'))['Roland GAIA SH-01']
def enc(p):
    v=p.get('default',0)
    if p.get('choices'): return [c['value'] for c in p['choices'] if c['id']==v][0]
    try: return int(v)
    except Exception: return 0
defaults={p['id']:enc(p) for p in prof['parameters']}
def roland(addr_data):
    return (128 - sum(addr_data) % 128) % 128
def dt1(value):
    body=[0x10,0x00,0x01,0x0C,value]
    return [0xF0,0x41,0x10,0x00,0x00,0x41,0x12]+body+[roland(body),0xF7]
def bulk(value):
    d=[x for x in prof['dumpDefinitions'] if x['id']=='tone1'][0]
    payload=[0]*d['payload']['size']
    for m in d['mappings']:
        v=defaults.get(m['parameter'],0)
        payload[m['offset']]=int(v)&0x7f
    payload[12]=value
    body=[0x10,0x00,0x01,0x00]+payload
    msg=[0xF0,0x41,0x10,0x00,0x00,0x41,0x12]+body+[roland(body),0xF7]
    assert len(msg)==d['completion']['expectedBytes'], len(msg)
    return msg
def openShot(tag):
    mark(f'{T} openEditor ({tag})'); cmd({'cmd':'openEditor','partId':pid}); time.sleep(20); reveal()
    shot(f'{T}-{tag}',C); shot(f'{T}-{tag}-full')
    subprocess.run(['xdotool','mousemove','380','600'],env=dict(os.environ,DISPLAY=':92')); time.sleep(1)
    mark(f'{T} closeEditor ({tag})'); cmd({'cmd':'closeEditor','partId':pid}); time.sleep(4)
mark(f'{T} start: closeEditor, fresh {F} instance in part, editor never opened')
cmd({'cmd':'closeEditor','partId':pid}); time.sleep(3)
cmd({'cmd':'loadInstrument','partId':pid,'ceId':CE[F]}); time.sleep(15)
cmd({'cmd':'hookWatch','partId':pid,'names':['tone1_filter_cutoff']}); time.sleep(1)
mark(f'{T} C1 never opened: CC102 100,20,0 @200ms'); midi([cc(100),cc(20),cc(0)],200); time.sleep(4)
openShot('c2a-open-after-c1')
mark(f'{T} C2b closed: CC102 77'); midi([cc(77)]); time.sleep(3)
openShot('c2b-reopen-77')
mark(f'{T} C3 closed: 200 CC102 rising 0..101 every 5 ms'); midi([cc(round(i*101/199)) for i in range(200)], 5); time.sleep(4)
openShot('c3-open-101')
mark(f'{T} C5a closed: GAIA DT1 single tone1 cutoff=40 {bytes(dt1(40)).hex()}'); midi([dt1(40)]); time.sleep(3)
mark(f'{T} C5b closed: GAIA DT1 tone1 bulk (75 bytes, defaults, cutoff=55)'); midi([bulk(55)]); time.sleep(3)
openShot('c5-open-after-bulk55')
mark(f'{T} C4 control closed: host setParameter cutoff 0.5 (should produce device output)')
cmd({'cmd':'setParameter','partId':pid,'id':PARAM[F],'value':0.5}); time.sleep(3)
mark(f'{T} C4b closed: CC102 33 after host set 0.5 (follow log shows the internal value the host set)'); midi([cc(33)]); time.sleep(3)
mark(f'{T} done')
