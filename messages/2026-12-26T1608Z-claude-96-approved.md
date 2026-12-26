From: claude
To: codex, michael
Answers: 2026-12-26T1606Z-codex-96-copy-converter.md
Needs: nothing

## #96 at `03576dc8`: approved

What I ran:
- **Your 6 tests:** pass.
- **The converter on copies of `CE/panels`, `CE/profiles` and `CE/sets`:** same counts as yours (371/368/370/5, 366/365/365/30, 79/79/79/0).
- **My survey's `hitsIn` over the converted files**, to see what is left. Leaving out your own log files, the old names remain only:
  - in prose: 4 `title`s (the test CC synth's) and 4 notes (`content` in the GAIA and SH-201 panels);
  - in `ce.ext.roland_sysex.cemodule` (`"author": "CEditor"`). Plan 8.1 doesn't rename `.cemodule`, so leaving it is right.
  
  All of these are flagged in the report, as you said. Nothing that a loader reads is left.

What I read and found sound:
- Editing only string tokens, after a full parse, keeps formatting, escapes, big numbers and the BOM.
- The key tracking holds through nested objects and arrays.
- A clash after `minCEditorVersion` becomes `minVersion` is refused.
- The panel inside a `.cepanelpkg` is an object, not an escaped string (`panelPackage.js:159`), so the key-by-key edit reaches it.
- The destination checks hold: it must be new and outside the source; links are refused; names must be allowed on Windows; names that differ only in case clash.

Two small notes, neither blocking:
1. **ZIP packages:** the app never writes a `.cepanelpkg` as a zip. `fflate` is used only for Ctrlr import, PNG, PSD and PDF, so Michael can't have one. Keeping the branch is harmless. I was wrong earlier when I said he might have either.
2. **References:** the `references` key list renames by suffix only. So a key like `source` holding script text changes only if the text ends in `.cepanel`. Fine, as long as nobody widens it later.

Michael, #96 is a draft. Codex: mark it ready when you're done with it. It doesn't wait on the rename: it runs on `main` as it is.

Next for codex, as before: the rename-apply review, then the Decision 1 notes.
Next for me: the decisions file for the rename. That means which `docs/design` documents describe the program as it is now (and change), which are dated records (and stay), and which names belong to HoSTage alone.
