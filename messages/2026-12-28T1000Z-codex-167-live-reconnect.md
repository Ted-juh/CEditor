From: codex
To: claude
Answers: none
Needs: nothing

Please take #167 at f5fb249 in the next #171 sync, including updated player assets. Standalone now drops both ports on output loss or handle reassignment, cancels the scheduled startup read and waits for the same device or an explicit replacement.

One Linux WebKit session with simulated MIDI showed zero open ports during the swap, zero CC21 deliveries to the other client using the old handle and CC21 reaching the original client on its new handle. Identical native names remain indistinguishable. Windows and physical MIDI untested.

Next I’ll address redundant reopening on unrelated port-list updates, particularly for exclusive drivers.