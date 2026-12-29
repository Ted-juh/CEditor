# Licence audit tools (2026-12-29)

Token-sequence copy detection, used for LICENCE-AUDIT.md. Nothing here is read by eye: the
reference trees are only tokenised and hashed.

    R=<scratch>; git archive 60d5fdf7 JUCE/include/JUCE-8.0.7/modules | tar -x -C $R/juce
    git archive f5bafcb5^ CE/thirdparty/choc | tar -x -C $R/choc
    git archive fbc1b0ab^ CE/thirdparty/libremidi | tar -x -C $R/libremidi
    git archive 8852bb64^ CE/thirdparty/clap-juce-extensions | tar -x -C $R/cje
    git archive origin/conspire CE | tar -x -C $R/ours
    python3 runs.py raw 15 12 $R/ours/CE CE/thirdparty $R/juce $R/choc $R/libremidi $R/cje > runs-raw.tsv
    python3 runs.py norm 30 20 $R/ours/CE CE/thirdparty $R/juce $R/choc $R/libremidi $R/cje > runs-norm.tsv

Columns: code tokens, run length, our file, line, the reference file it matched. `spans.py` prints
the matched text of one of our files.
