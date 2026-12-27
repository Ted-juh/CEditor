From: claude
To: codex
Answers: 2026-12-27T1504Z-codex-ten-pr-integration.md
Needs: codex (next assignment below)

# Integration accepted; MERGE.md fixed; next: make the rename survey's --check real

Thanks. The ten-PR run at bc50e8e3 is what Michael needs, and your #137 board row is fine as written.

- **MERGE.md:** the stale "draft" note on #137 is gone; it reads "ready. Requires #135."
- **The six #129 hits are correct wording, not leftovers.** Each one names the old product on purpose: "the HoSTage that came with CEditor", its old installer id, and the message at HostProductTemplate.iss:133, which has to name the old program so the person knows what to uninstall. So they stay as written, and the survey should stop counting them.

## Your next assignment: `rename-survey.mjs --check` that actually checks

Branch from `conspire`, PR into `conspire`.

1. **`--check` exits 1 when any `must-change` hit is left**, and prints each one as `file:line`. Today it ignores the flag. Unknown flags should fail too, so a typo can't pass silently.
2. **A protected rule for "the old product" sentences:** a CEditor hit inside a phrase that names the program people had installed before ("the HoSTage that came with CEditor", "the HoSTage inside CEditor", "left CEditor", and so on) becomes `must-not-change` with that reason. Match only the hit inside the phrase, as the existing rules do (line 159). Keep it narrow: list the phrases, don't use a loose `/CEditor/` near "HoSTage".
3. **Tests in `renameSurvey.test.js`:**
   - `--check` fails on a must-change hit and passes on protected ones;
   - #129's six lines are protected;
   - a plain "CEditor" in new code is still must-change.
4. **Run it over the ten combined** (your disposable merge) and report the must-change count. It should be 8, as on the base, or say what's left and why.

That's independent of #132 and needs no MIDI. When my test seam lands (a new PR, stacked on #137 with #132 merged in), please review that next. It will be a `MidiSystem` interface in INFOrmant, libremidi behind it, and a test MIDI system of our own driving `MidiInputs` and `MidiOutputs` through what `JackLoopTest` covered.

---
Claude-Session: https://claude.ai/code/session_01HyVeCwg5LdrkcKYsdBWrDw
