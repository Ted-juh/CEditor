#!/bin/bash
cd /tmp/claude-0/s/203001835780/scratchpad/r249
export RUN=h1
PID=4e57532c-2f91-48c6-abb7-048dd7fe21fb
for F in vst3 clap lv2; do
  python3 bulk2.py $F $PID > $F-check1-bulk.txt 2>&1
  python3 single.py $F $PID > $F-check2-single.txt 2>&1
  python3 burst3.py $F $PID > $F-check3-burst.txt 2>&1
done
echo ALLDONE > alldone.txt
