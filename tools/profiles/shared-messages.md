# Shared messages

[Reviewed addresses and parameter IDs](../../CE/web/test/fixtures/sharedMessages.tsv) lists the 57 shared CC addresses and 1,964 EXi addresses in the generated profiles. These count addresses once per profile, unlike the round trip which counts endpoint sends. Distinct data ranges can share an address without sharing a value.

Run `node CE/web/test/sharedMessages.test.js` after regenerating profiles. It compares writable CC numbers (including fine halves) and SysEx templates with addresses expanded and data widths preserved. It does not compare dumps, NRPN sequences, or custom expressions that happen to evaluate to the same bytes. Review the source table before changing the inventory. The rows marked for hardware checks record existing uncertainties. Never infer which control moved from those rows alone.

The channel column is part of the CC key. All parameters on one row have **the same channel expression**. No channel setting separates them. For EXi, each suffix in the table has the prefix `exi1` for slot 0B and `exi2` for slot 0C, on both KRONOS and NAUTILUS. Each slot's five-byte ID consists of the slot followed by the four bytes shown. The test expands and compares each set independently.

## Documented sharing

- **Behringer WAVE** — the manual's controllers (pp. 34–38) target A, B or both according to Group Select (CC 31).
- **Jomox** — Alpha Base and Mk II CC 93 on channel 16 selects mutes by value. XBASE 888 and 999 use value bands for source/reverse (62), sample (63), free/sync (75, 79) and mute/filter (93). See the corresponding controller rows in `jomox/tables`.
- **Korg** — microKORG MIDI Implementation *3 assigns the same controls differently in synth and vocoder mode. For EXi the slot's Algorithm Type chooses the engine in Prog_EXi.txt. Short choices have leading zeroes and can occupy exactly the same three bytes as signed parameters.

## Corrected in the generator

M.Brane 11 pp. 25–26 repeats Noise, Decay and Noise Filter (109, 110, 112). Mod.Brane 11 p. 29 repeats those plus M1 and M2 Pitch (108, 111). The snare captions denote the same controller, name and range. The first ID remains. For existing panels using a duplicate ID, remove the trailing 2 from the affected noise2, decay2, noiseFilter2, m1Pitch2 or m2Pitch2 binding. M.Brane's standalone LSB pitches on 108 and 111 remain separate from the high-resolution pitch pairs.

## Awaiting hardware evidence

- **Elektron Digitone and Keys** — OS 1.44 Appendix B pp. 96–99 pairs track CC 13, 14, 16 with fine 45, 46, 48 for Delay Send, Reverb Send and Ratio B. Filter Trig, LFO Trig and Portamento On use the same coarse controllers. A distinct fxChannel separates chorus.reverbSend, chorus.mixVolume and delay.pingpong respectively. It cannot separate two track parameters. Capture both controls for each pair.
- **Korg** — Prog_EXi_Common.txt and SGX-2 in Prog_EXi.txt both list output pan and patch level at slot + 03 00 03 00 and 03 00 06 00. Check common output versus SGX-2 even with the engine known.
- **Modal** — SKULPTsynth SE v2.1 p. 21 prints both source and destination on CC 101–108. Check both ends of each slot.
- **Nord** — the four controller tables cited in the inventory each give two meanings to one number. Organ 3 p. 33 prints both rows without the channel asterisk. Verify Upper and Lower with separate manual channels before assigning lowerChannel.
