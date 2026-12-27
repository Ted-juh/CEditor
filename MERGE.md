# Merge order for Michael

[Open PRs](https://github.com/Ted-juh/CEditor/pulls) · [Detailed checks](CHECKS.md) · 26 December 2026

**Every pull request here merges into `conspire`, not `main`.** `main` stays your stable CEditor, untouched, until you decide otherwise. **You decide when to merge.** Use **Create a merge commit** to keep shared history. Wait for the author to make drafts ready. After each group, update your local `conspire` before testing.

## 1. Home checks

- #104 adds the Windows test script.

In x64 Visual Studio Developer PowerShell, from the repo root, run the first line once. Run the second now and after each group. Compare its summary with the dated file.

```powershell
.\tools\scripts\home-checks.ps1 -WhatIf
.\tools\scripts\home-checks.ps1
```

## 2. MIDI and plugin trials

- #91 separates the MIDI monitor from the editor.
- #92 adds standalone INFOrmant. Review #111 and #112 together. #113 follows #112 and targets its branch. #113 already includes #114’s regression tests. Skip #114. If landing the stack together, bring #113 into #112 before #112 goes into #92. Check the combined page and program before landing #92.
- #94 adds Panel Probe for CLAP and VST3.
- #117 documents the Windows syntax check from Linux. The Windows build and DAW checks below still apply.
- #116 adds the shared monitor functions only. Neither app uses them yet.

Run home checks. Open the editor and the MIDI monitor. **Windows** — run `build-informant.cmd`, play a real synth and retry a busy port. Follow [Panel Probe’s build and DAW checks](https://github.com/Ted-juh/CEditor/blob/2db758e6b62a01dbe245ed6f7ca95f23fbd6a618/CE/plugin-probe/README.md) in both formats.

**Decision 1** — tell us whether to continue without JUCE. The rename and HoSTage split stand either way.

## 3. Tools and editor

- #96 converts copies of old files. After the rename, test copies in a new folder and check linked images and profiles.
- #97 checks 829 saved documents.
- #98 measures number precision when saving and searching.
- #99 lists generators and names that must stay fixed.
- #109 removes false profile warnings. Check DeviceProfileEngine in the home checks.
- #115 removes duplicate Jomox controls. Check existing bindings and see [the hardware checks](CHECKS.md) for shared messages.
- #101 separates Designer services. Includes #91 and targets its branch. **Skip the separate merge.**
- #105 centralizes product names. **Skip this too. It’s in #106.**
- #106 names the module tabs. **Wait for Codex to refresh it after group 2**, then merge it into `conspire` for #101 and #105 together. #113 and #106 both change `docs/api-explorer.html`. Codex will regenerate it with `node tools/scripts/gen-api-explorer.mjs` and refresh generated help.

- #121 fixes unnecessary animation notifications and can merge in any order.
- Merge #122 before #123. #123 builds on #122. Check the GAIA Script Editor on Windows as described in [CHECKS.md](CHECKS.md).

Run home checks. Compare #97’s counts per [CHECKS.md](CHECKS.md). **Windows** — check MIDI capture in the Designer and labels at 150% scaling.

## 4. Separate host, then help

- #95 makes HoSTage a separate app with Build product.

Run home checks. **Windows** — build both installers per [CHECKS.md](CHECKS.md), install them and check Build product in HoSTage and no HoSTage menu in CEditor.

- #110 after #109. Check the Roland wire changes in CHECKS.md.
- **#108 last.** Generates help during builds. Wait for Codex to refresh it from `conspire` and verify the merged manuals.

Run home checks again. **Windows** — open Documentation in the rebuilt app and move the same heading into its own window.

## If blocked

Tell us the PR number on the hub. Its author updates the branch and retests. Leave conflicts to us. #95, #106 and #115 overlap in generated help. #108 removes that file and overlaps with #105 and #106 in Vite settings.

After #108, Claude runs `rename-run` on a separate branch and opens the rename PR. Codex reviews it. You decide on that merge.
