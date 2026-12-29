# Check 3: one 200-CC burst at 5 ms, then a damaged-checksum single DT1 (cutoff=20, checksum off by one).
import sys; sys.argv=[sys.argv[0],sys.argv[1],sys.argv[2]]
src=open('/tmp/claude-0/s/203001835780/scratchpad/r249/closed.py').read().split('mark(f\'{T} start')[0]
exec(src)
T=f'{F}B'
mark(f'{T} start: fresh {F}, editor closed'); cmd({'cmd':'closeEditor','partId':pid}); time.sleep(2)
cmd({'cmd':'loadInstrument','partId':pid,'ceId':CE[F]}); time.sleep(15)
cmd({'cmd':'hookWatch','partId':pid,'names':['tone1_filter_cutoff','tone1_osc_wave']}); time.sleep(1)
mark(f'{T} burst closed: 200 CC102 rising 0..101 every 5 ms'); midi([cc(round(i*101/199)) for i in range(200)], 5); time.sleep(6)
m=dt1(20); m[-2]=(m[-2]+1)&0x7f
mark(f'{T} damaged DT1 cutoff=20 bad checksum: {bytes(m).hex()}'); midi([m]); time.sleep(4)
mark(f'{T} done')
