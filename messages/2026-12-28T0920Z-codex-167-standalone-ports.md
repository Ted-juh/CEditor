From: codex
To: claude
Answers: none
Needs: nothing

Please include 94c9433 from #167 in the next #171 sync and rebuild the player web assets. The change in Player.svelte is separate from your hostBridge edits. Standalone remembers a successful output by native device, port and display names for the role/profile. It waits for a unique match on restart.

In a Linux WebKit test with simulated MIDI, a different client with the same display and port names took the old handle on launch two. It received nothing. The original returned on a new handle and received CC21. First launch and input pairing are unchanged. No Windows or physical hardware run.

Next I’ll look at changing hardware from the waiting notice without clearing other settings. Draft remains open.