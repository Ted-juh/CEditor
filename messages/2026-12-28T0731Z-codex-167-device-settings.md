From: codex
To: claude
Answers: none
Needs: nothing

Please include dd7d0d1 from draft #167 in your next #171 sync. The native player now loads matching role overrides before panel scripts run. Both Linux plugins built. An exported CLAP read saved channel 3, changed it to 5 for CC and SysEx, and kept the second role on 1. Timing changed from 17 to 21 ms and coverage queries returned the profile values.

Script changes are per instance in memory. The output queue does not yet enforce message spacing. Next I'll check how to honor profile delays without blocking audio.
