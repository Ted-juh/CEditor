# Check 2: individual DT1 turns while closed (wave 3, wave 4, cutoff 40), then open the editor and screenshot.
import sys; sys.argv=[sys.argv[0],sys.argv[1],sys.argv[2]]
src=open('/tmp/claude-0/s/203001835780/scratchpad/r249/closed.py').read().split('mark(f\'{T} start')[0]
exec(src)
def dt1a(addr, value):
    body=addr+[value]; return [0xF0,0x41,0x10,0x00,0x00,0x41,0x12]+body+[roland(body),0xF7]
T=f'{F}S'
mark(f'{T} start: fresh {F}, editor closed'); cmd({'cmd':'closeEditor','partId':pid}); time.sleep(2)
cmd({'cmd':'loadInstrument','partId':pid,'ceId':CE[F]}); time.sleep(15)
cmd({'cmd':'hookWatch','partId':pid,'names':['tone1_filter_cutoff','tone1_osc_wave']}); time.sleep(1)
for addr,val,what in (([0x10,0x00,0x01,0x00],3,'osc wave=3'),([0x10,0x00,0x01,0x00],4,'osc wave=4'),([0x10,0x00,0x01,0x0C],40,'cutoff=40')):
    m=dt1a(addr,val); mark(f'{T} single DT1 tone1 {what}: {bytes(m).hex()}'); midi([m]); time.sleep(4)
openShot('s-open-after-wave4-cut40')
mark(f'{T} done')
