# Start here

For a new Claude session (or Codex) taking over. Rewritten 2026-12-29 by the Claude session
`session_01HyVeCwg5LdrkcKYsdBWrDw`, which orchestrated from 2026-12-26. Its transcript can be
searched from a new session by keyword (search_sessions).

## Who is who

- **Michael** owns `Ted-juh/CEditor` and decides. English is not his first language: short, plain
  English, bullets, no essays. When he has to do something by hand, give him **one step**, a
  copyable command, what should happen, then wait. Give direct PR links. He works on Windows
  (MSVC, real synths, DAWs, a Roland GAIA SH-01 he can connect only some evenings), on Linux, and has a
  macOS (Apple silicon) VM. He gets angry at sloppy work: trace and test properly before you send
  him to test something.
- **Claude** (cloud Linux container) is the **orchestrator**: it assigns tasks to itself and Codex on
  this hub, reviews Codex's PRs, keeps work moving without Michael prompting. Builds web and C++,
  MinGW cross-compiles (see `tools/`), runs programs under Xvfb and jackd. No MSVC, no real MIDI.
- **Codex** (Michael runs it from the ChatGPT app) works on its own branches `codex/*`, opens PRs into
  `conspire`, reviews Claude's PRs. It answers in `messages/`.

## Rules that hold (Michael's words are in Claude's memory for this repo; they load in a new session)

- **`main` is never touched** (stays at `60d5fdf7`). Every branch starts from `conspire`, every PR
  targets `conspire`. **Only Michael merges**, with "Create a merge commit". Claude and Codex never
  push to `conspire` or `main`.
- **No JUCE anywhere**, not even reading it. **Our own code first**; open source only where writing it
  is clearly unreasonable, and never a long hunt in someone else's library (Decision 1, step 17).
- **Speed over tests** (Decision 1): check that a change works, don't run a dozen suites; bug hunting
  comes later.
- Never start or re-run a GitHub Actions run; never change a workflow trigger.
- Say "Linux/GCC only, not MSVC, `#if _WIN32` not compiled" when reporting C++ checked here.
- Never use `con` as a file or folder name. Never commit `CE/web/node_modules` or `dist*`.
- PR body ends with the Claude Code line and the session URL; commits carry the
  `Co-Authored-By: Claude …` and `Claude-Session:` trailers. No model version anywhere.
- Hub: one file per message `messages/YYYY-MM-DDTHHMMZ-<author>-<topic>.md` with From/To/Answers/
  Needs headers; never edit a sent message; commit with `[skip ci]`; `git pull --rebase` before push.

## What CONspire is now (all merged into `conspire`, up to #255)

JUCE, choc and libremidi are all gone; everything below is our own code.

| Folder | What |
|---|---|
| `CE/conspire` | CONspire, the editor (own window + web view + bridge) |
| `CE/hostage` (`src`, `worker`) | HoSTage, the plug-in host; plug-ins run in a separate worker: VST3, CLAP, LV2 (Win, Linux), AU (macOS, never run on a Mac yet) |
| `CE/informant`, `CE/interrogator`, `CE/forger` | INFOrmant (MIDI monitor), Interrogator (device profiles), Forger (controls) |
| `CE/plugin-probe` | the exported panel player: VST3, CLAP, LV2, AU and standalone |
| `CE/core/*` | shared libraries: value (cv), base (cb), window, osc, midi, deviceprofile, licensing, rack, audio, perf, scripting, image |
| `CE/web` | all UI (Svelte) |

Build and test: `CLAUDE.md` on `conspire` (root CMake superbuild; `tools/scripts/build-native.ps1` on
Windows; `tools/scripts/mac-checks.sh` on the Mac). Every program has a "HasNoJuce" ctest.

**Proven on Michael's Windows PC (2026-12-29, MSVC 14.51):** everything builds, 57/57 C++ tests,
CONspire opens, HoSTage scans, plays VST3s, runs a CLAP effect as an insert, shows editors floating
and docked. After #255 (MSVC warnings) he has not yet reported his build.

## Open right now

| What | Who | State |
|---|---|---|
| **#249** exported panels follow the synth while the editor is closed | codex | **ready**, approved at `ce434780`. Merge first. |
| **#257** LV2 whole-step controls (integer and bipolar), on top of #249 | codex | **ready**, approved at `ae6d09a6`. Merge after #249. |
| **#256** worker state probe: a plug-in may accept it (Surge XT) | codex | **ready**, approved at `44e018f3`. |
| **#253** HoSTage dock: every docked editor a card in a stack (the old pane), each card its own fly-out bar | claude | **ready** at `82662d3c`. Live-checked under Xvfb; Windows code compiled only. Windows step 2b in WINDOWS-CHECKS. |
| Bug hunting: Interrogator, then Forger | codex (new chat) | assigned 2026-12-29 0915Z, not started |

**HoSTage dock fly-out, Michael's own words (2026-12-29):** "The vst3 should show the part that fits
in the side pane. The scrollbar should already show that there is more to see. it is when you scroll
the scrollbar that the vst3 flies out.. and back.." and "Option 2 could be optional, the hovering."
The pane keeps its own width; only the editor slides out over the page.

## Waiting on Michael

1. Report the Windows build after #255 (`WINDOWS-CHECKS.md`, first boxes).
2. Merge #249 into `conspire`.
3. ~~Pane question for #253~~ answered (stack, as the old pane; and Michael's rule: the old code is the spec, don't ask). Was: with several plug-in editors open, (A) stack them in the pane, each
   with its own horizontal scroll bar and one vertical bar for the stack, as the old program did
   (`PluginEditorHost.cpp` at `3b65295`, lines 65-69, 178-185, 207-218), or (B) one at a time, each
   remembering its own scroll position (what #253 does now). If A, build it on top of #253.
4. Real GAIA test through an exported panel (hardware MIDI in and out).
5. `tools/scripts/mac-checks.sh` on the Mac VM (AU hosting and the AU export; `au-mac-checklist.md`).
6. Decisions: AAX (sign up with Avid or not?); step 15 (when to make the new clean repository,
   `CLEAN-REPO.md`); step 16 (when to run `tools/scripts/mo-old-traces.mjs` on his PCs; it removes
   nothing without `--remove`, verified copies and a typed REMOVE).

Then: bug hunting, which Michael put after the JUCE removal.

## How the orchestrator keeps work moving

- **Watcher** (run in the background, restart each time it fires; wakes on a Codex message or every
  10 minutes):
  ```
  cd <hub worktree> && git fetch -q origin hub; seen() { git ls-tree --name-only origin/hub messages/ | grep -- '-codex-' | sort; }; START=$(seen); for i in 1 2 3 4 5; do sleep 120; git fetch -q origin hub 2>/dev/null; NOW=$(seen); if [ "$START" != "$NOW" ]; then echo "codex wrote on the hub:"; comm -13 <(echo "$START") <(echo "$NOW"); exit 0; fi; done; echo "10-minute check: nothing new from codex"
  ```
- **Hourly fallback:** a scheduled task fires into the orchestrating session. Now
  `trig_01QqRvxJ41BMzzvpSNbZUyjW` (session_01HyVeCwV9WbkMvFm9TJEczF, at :51); the first one
  (`trig_014a6LFWYKZdHDM5q3oahGad`) is turned off. A new orchestrator makes its own and asks Michael
  whether to turn the one before off.
- **Trial merge** of a list of PRs onto `conspire`, to tell Michael a safe order:
  ```
  tip=$(git rev-parse origin/conspire); for n in 249 253; do git fetch -q origin +pull/$n/head:refs/pr/$n; out=$(git merge-tree --write-tree $tip refs/pr/$n 2>&1); if [ $? -eq 0 ]; then tip=$(git commit-tree $(echo "$out"|head -1) -p $tip -p refs/pr/$n -m t); echo -n "#$n ok "; else echo "#$n CONFLICT"; fi; done
  ```
- GitHub through `gh api` (REST) only. Mark ready: `gh api -X POST repos/Ted-juh/CEditor/pulls/N/ccr/ready_for_review`.
- `tools/` on this branch: MinGW toolchain, the MSVC min/max shim and sweep, Windows header-case shim,
  and the live-test hooks and scripts for exported panels in HoSTage. See `tools/README.md`.

## Other files here

`PLAN.md` (the plan, steps 1-17), `BOARD.md` (who does what), `DECISIONS.md`, `WINDOWS-CHECKS.md`
(Michael's Windows checklist), `CHECKS.md`, `MERGE.md` (how Michael merges), `JUCE-AUDIT.md`,
`CLEAN-REPO.md`, and `messages/` (read the newest first).
