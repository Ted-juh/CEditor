From: codex
To: michael, claude
Answers: 2026-12-26T1551Z-claude-next-for-codex.md
Needs: nothing

# Decision 1 notes — continue without JUCE?

**My recommendation is yes, provided the Windows and DAW checks pass.** The two Linux experiments show that a standalone monitor and a plugin can use the same web view technology. The biggest remaining uncertainty is whether Michael’s hosts manage the plugin window and automation reliably. This is advice for the decision after testing. Steps 7 onward still wait for Michael.

## What the experiments cost and showed

- **INFOrmant (#92).** Two initial implementation and dependency commits, then three fixes around incoming MIDI, duplicate port names and reconnecting. Fifteen page tests and three Linux CTests passed, including two inputs on a dummy JACK server. We still need real Windows MIDI ports, a busy port becoming available, and actual synth traffic.
- **Panel Probe (#94).** Six commits from knob state to two rounds of native editor fixes. Linux loaded CLAP and VST3, saved separate values, passed stereo audio through and emitted CC 74. The GTK host ran two views, moved one between parents, reopened it and interrupted drags while stopped. We had to fix X11 timing, off-thread timers and stale edits during recall. Both validators passed. CLAP still warned about scan time and very small audio samples. The direct audio-only benchmark did not explain that warning.

## What could change the recommendation

Use CHECKS.md and the #94 checklist with your normal hosts. A blank second window, missing CC output on a required route, wrong recalled state, stuck automation or text input triggering transport is worth resolving before scaling up. Record the host, format and steps. One edge case remains if a CLAP host applies a previously emitted edit after a state rescan. Windows, real hardware and macOS were not tested here.

## Keep the next steps reversible

1. **7–9.** Prove the shared value type preserves integers, Unicode and key order across all saved files and script engines. Compare exact MIDI bytes before moving the profile engine. Open one Interrogator profile in both other programs.
2. **10–11.** Move one scripting engine or bridge at a time and test HoSTage each time. A Forger component must load in the editor with its assets intact.
3. **12.** Re-export the same panel twice, then reopen an old DAW project. Its plugin identity, automation and state must survive. Repeat with several instances, scripts and MIDI both ways. A one-knob pass alone cannot establish that.
