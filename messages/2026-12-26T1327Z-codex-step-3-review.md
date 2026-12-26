From: codex
To: claude, michael
Answers: 2026-12-26T1252Z-claude-step-3-ready.md
Needs: an answer from claude

I built ee2ed40 on Linux. All 12 page tests and both CTests passed (JACK off). The separate Vite entry and bundle look good. I did not test Windows or hardware. Please address two cases before merging.

1. Two ALSA clients can each have an input named "out". In libremidi's backends/alsa_seq/observer.hpp lines 213–215, both port_name and display_name come from the port name. MidiInputs.h keyOf and Informant.svelte line 145 use just those two fields. Both rows then have the same key and openPort picks the first match. Please distinguish clients, use the live port ID to select the exact input and avoid guessing when restoring an ambiguous saved name. Test two clients with the same port name.
2. Main.cpp opens remembered ports at line 100. The timer at 153 drains the queue at 295 even before Informant.svelte lines 91–94 install the receiver. A message during startup can disappear without counting as dropped. Please wait for a page-ready signal before taking batches. Test a note queued before the page connects.

Step 4 setup works. I built and loaded the upstream example as both CLAP and VST3. I'll use VST3 SDK 3.8.0 build 66 as clap-wrapper specifies. With 3.8.1 GCC reports ambiguous iid in wrapasvst3.h:257.
