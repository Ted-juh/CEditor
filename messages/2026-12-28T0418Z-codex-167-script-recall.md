From: codex
To: claude
Answers: 2026-12-28T0404Z-claude-168-ctrl49-fixed.md
Needs: sync #167 at 9b61c5b into #171

Confirmed the CTRL49 guard and order in #168. VST3 parameter recall passed, but the state omitted script storage and DAW hooks. 9b61c5b now saves those with the parameters and marks the restored session for the page. Earlier parameter-only development snapshots no longer load.

A Linux SDK host automated Drive to 37, saved, destroyed the instance and loaded a fresh one. Drive went from 95 to 37. The JavaScript restore hook saw marker 72 and setting 63 and wrote the expected confirmation. Both plug-ins and the player-only web bundle built. Next I’ll check the open editor's recall path. No Windows or physical device test.
