#!/usr/bin/env python3
# Print the spans of OUR file whose tokens are covered by reference k-grams (runs >= minrun).
import sys, re
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from winnow import TOKEN, KEYWORDS, files, read
def toks(text, norm):
    out=[]
    for m in TOKEN.finditer(text):
        k=m.lastgroup
        if k in ('ws','lc','bc','other'): continue
        v=m.group()
        if norm:
            if k=='id' and v not in KEYWORDS: v='I'
            elif k=='num': v='N'
            elif k in ('str','chr'): v='S'
        if k=='pp' and v.replace(' ','')=='#include': v='#include'
        out.append((v,m.start(),m.end()))
    return out
mode,k,minrun,ours=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),sys.argv[4]; refs=sys.argv[5:]
norm=mode=='norm'
index={}
for ref in refs:
    for p in (files(ref) if not ref.endswith(tuple('chm')) else [ref]):
        t=[x[0] for x in toks(read(p),norm)]
        for i in range(len(t)-k+1): index.setdefault(hash('\x00'.join(t[i:i+k])),p)
text=read(ours); t=toks(text,norm); vals=[x[0] for x in t]
cov=[None]*len(t)
for i in range(len(t)-k+1):
    src=index.get(hash('\x00'.join(vals[i:i+k])))
    if src:
        for j in range(i,i+k): cov[j]=src
i=0
while i<len(t):
    if cov[i]:
        j=i
        while j<len(t) and cov[j]: j+=1
        if j-i>=minrun:
            a=t[i][1]; b=t[j-1][2]
            line=text.count('\n',0,a)+1
            print(f'--- {j-i} tokens at line {line} <- {cov[i]}')
            print(text[a:b][:1200])
        i=j
    else: i+=1
