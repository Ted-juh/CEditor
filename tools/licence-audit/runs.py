#!/usr/bin/env python3
# Every run of our tokens covered by reference k-grams, with how much of it is code (identifiers,
# keywords) rather than numbers and punctuation. Output: TSV sorted by code tokens.
import sys, os, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from winnow import TOKEN, KEYWORDS, files, read
def toks(text, norm):
    out=[]
    for m in TOKEN.finditer(text):
        k=m.lastgroup
        if k in ('ws','lc','bc','other'): continue
        v=m.group(); code = k in ('id','str','chr','pp')
        if norm:
            if k=='id' and v not in KEYWORDS: v='I'
            elif k=='num': v='N'
            elif k in ('str','chr'): v='S'
        if k=='pp' and v.replace(' ','')=='#include': v='#include'
        out.append((v,m.start(),code))
    return out
mode,k,mincode,ours,skip=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),sys.argv[4],sys.argv[5]; refs=sys.argv[6:]
norm=mode=='norm'
index={}
for ref in refs:
    for p in files(ref):
        t=[x[0] for x in toks(read(p),norm)]
        for i in range(len(t)-k+1): index.setdefault(hash('\x00'.join(t[i:i+k])),p)
rows=[]
for p in files(ours):
    if skip in p: continue
    text=read(p); t=toks(text,norm); vals=[x[0] for x in t]
    cov=[None]*len(t)
    for i in range(len(t)-k+1):
        src=index.get(hash('\x00'.join(vals[i:i+k])))
        if src:
            for j in range(i,i+k): cov[j]=cov[j] or src
    i=0
    while i<len(t):
        if cov[i]:
            j=i
            while j<len(t) and cov[j]: j+=1
            code=sum(1 for x in t[i:j] if x[2])
            seg=vals[i:j]; g=[tuple(seg[a:a+12]) for a in range(max(0,len(seg)-11))]
            diversity=len(set(g))/max(1,len(g))
            if code>=mincode and diversity>=0.6:
                rows.append((code,j-i,p,text.count('\n',0,t[i][1])+1,cov[i]))
            i=j
        else: i+=1
rows.sort(reverse=True)
for r in rows: print('\t'.join(map(str,r)))
