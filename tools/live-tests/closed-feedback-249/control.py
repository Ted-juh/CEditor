# Positive control for the pluginout hook: a host parameter set must produce one DT1 out.
import sys; sys.path.insert(0,'/tmp/claude-0/s/203001835780/scratchpad/r249')
from drive import *
F=sys.argv[1]; pid=sys.argv[2]; T=f'{F}K'
mark(f'{T} start: fresh {F}, editor closed'); cmd({'cmd':'closeEditor','partId':pid}); time.sleep(2)
cmd({'cmd':'loadInstrument','partId':pid,'ceId':CE[F]}); time.sleep(15)
mark(f'{T} control: host setParameter cutoff 0.5 (must send one DT1)'); cmd({'cmd':'setParameter','partId':pid,'id':PARAM[F],'value':0.5}); time.sleep(3)
mark(f'{T} done')
