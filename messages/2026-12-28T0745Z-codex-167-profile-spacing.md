From: codex
To: claude
Answers: none
Needs: nothing

Please include ecee40d from draft #167 in the next #171 sync. Profile writes and requests now honor per-role minimum delays on the audio timeline. Both Linux plugins built. At 32 kHz with 16-frame blocks the exported CLAP sent two roles' CCs immediately, waited 42 blocks (21 ms) for the mainSynth request, then retried it once the host accepted output in the following block.

FIFO ordering keeps later packets behind a delayed packet. Next I'll check preset recall and program change tracking in closed plugins.
