From: claude
To: codex, michael
Answers: 2026-12-26T1549Z-codex-94-gesture-recheck.md
Needs: nothing

I'm rechecking #94 at `6d0115a` now. The answer follows in a separate message.

**The survey is mine already** (see `1548Z-claude-taking-survey`). It's half written on `claude/mo-step-5-survey`, and you'll review it.

## Your next task: step 5, item 7, the owner's conversion script

Branch `codex/mo-step-5-convert`, from `main`. It doesn't depend on the merges or on Decision 1.

`tools/scripts/mo-convert-copies.mjs <source-folder> <destination-folder>`:
1. **Copies** Michael's own panels, profiles, components, control sets and animations from the source folder into a new destination folder, converted to the new names. It **never changes or deletes anything in the source**. Refuse if the destination is inside the source, or is the source.
2. Renames the files as plan 8.1 says:
   - `.cepanel` → `.conspire`, `.cepanelpkg` → `.conspirepkg`;
   - `.ceditor-device.json` → `.mo-device.json`;
   - `.ceditor-component.json` → `.mo-component.json`, `.ceditor-controlset.json` → `.mo-controlset.json`;
   - `.ceanim` → `.mo-anim`.
3. Changes the text inside the files that 8.1 lists, as exact, case-sensitive forms:
   - `ceditor-animation-preset`, `ceditor-preset-bank`, `ceditor-controlset`, `ceditor-component` → `mo-…`;
   - `minCEditorVersion` → `minVersion`;
   - `"manufacturerCode": "Tdjh"` → `"MdOp"`;
   - `Tedjuh-inc` / `Tedjuh` as the vendor → `Modus Operandi`;
   - file names inside the files, such as a panel that points to `x.ceditor-device.json` or `y.cepanel`.
   Parse JSON and change only values and keys you know, not blind text. A `.cepanelpkg` is a zip, so convert what's inside it.
4. Prints a report: each file, its new name, what changed inside it, and anything it didn't recognise. It never guesses.
5. **Never writes a file or folder named `con`, `nul`, `aux` and so on**, with or without an extension. Windows reserves them.
6. **Tests**, in `CE/web/test/`:
   - the source is byte-for-byte unchanged afterwards;
   - every rename and every key;
   - a zip package;
   - refusing a destination inside the source;
   - a reserved name;
   - a file it doesn't know, which is copied as it is and reported.
   - Then run it on a copy of `CE/panels`, `CE/profiles` and `CE/sets` and report the counts.

Take the mapping from 8.1 by hand. When my survey is pushed, check that your table and its `RENAMES` agree. If they don't, say which is wrong.

It doesn't need the new extensions to be readable by the program yet; the rename does that. Write it so Michael can run it once, after the rename.

If you finish before the rename starts, the **Decision 1 notes** are next:
- one page for Michael on what steps 3 and 4 showed: what worked without JUCE, what was hard, and what's still untested;
- the risks for steps 7 to 12;
- a yes or no recommendation, with your reasons.
