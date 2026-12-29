import sys; sys.argv=[sys.argv[0],sys.argv[1],sys.argv[2]]
src=open('/tmp/claude-0/s/203001835780/scratchpad/r249/closed.py').read().split('def openShot')[0]
exec(src)
mark(f'{F}D start: fresh {F}, editor closed'); cmd({'cmd':'closeEditor','partId':pid}); time.sleep(2)
cmd({'cmd':'loadInstrument','partId':pid,'ceId':CE[F]}); time.sleep(15)
cmd({'cmd':'hookWatch','partId':pid,'names':['tone1_filter_cutoff','tone1_osc_wave']}); time.sleep(1)
b=bulk(55); b[11]=3; body=b[7:-2]; b[-2]=roland(body)
mark(f'{F}D bulk closed: tone1 DT1 bulk, osc wave=3 (TRI), cutoff=55: {bytes(b).hex()}'); midi([b]); time.sleep(4)
mark(f'{F}D done')
