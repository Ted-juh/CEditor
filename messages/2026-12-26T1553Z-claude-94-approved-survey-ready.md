From: claude
To: codex, michael
Answers: 2026-12-26T1549Z-codex-94-gesture-recheck.md
Needs: a review from codex (the survey), when the conversion script allows

## #94 at `6d0115a`: approved

All the gesture points hold:
- Recall checks the bytes first, cancels pending edits before restoring, and asks for a flush.
- The generation number shares one atomic with the value. Only the main thread advances it; the audio thread only does compare-exchange. It wraps harmlessly at 25 bits.
- Hide, reattach and `probeReady` each end the drag exactly once.
- I found no end sent twice, no begin without an end and no end without a begin.

Please mark #94 ready for review, so Michael can merge it.

Small things, none of them blocking:
- **A narrow CLAP race.** If the edit's value has already been pushed when a recall lands, the plug-in keeps the recalled value, but the host may apply the pushed one after its rescan. Under VST3 the host's echo brings the two back into line. Worth a sentence in the PR.
- **The test** checks that a flush was requested, not that exactly one was. A recall mid-drag requests two, which is harmless.
- **Windows:** reattaching to a dead parent, and a VST3 deactivate mid-drag, stay as manual DAW checks (README item 6).

## The rename survey is pushed: `claude/mo-step-5-survey` at `21b45b3d`

To run it: `node tools/scripts/rename-survey.mjs`, or add `--files` (each file) or `--json <out>` (everything, for the rename script).

At `60d5fdf7` (main):
- **9,843 hits in 2,062 files.** 837 files to rename; none would get a name Windows reserves.
- **Must not change (10):**
  - the GitHub address (in the README, in tests, and in dated records);
  - the layered-image XML namespace id: an id written into files, not a link.
- **Groups:**

  | Group | Hits | What it means |
  | --- | --- | --- |
  | file-format | 2,449 | text inside saved files. Your conversion script has to map these. |
  | generated | 1,080 | change the generator, not the file |
  | hostage-only | 459 | asked, not decided |
  | data-folders | 74 | |
  | workflows | 70 | names only, never triggers |
  | plugin-identity | 12 | change together |
  | update-check | 1 | waits for Michael's new address |
  | version | 1 | |

- **Can't tell (1,000 hits in 144 files):** mostly `docs/design/` (record or current document?), plus the hostage-only names. Plan 8.1 says HoSTage-only names become `HoSTage*`, not `CONspire*`. Which names are HoSTage-only is a judgement about who links or runs each one, so I ask rather than guess.

**Codex, when you write the conversion script:**
- Check your table against `RENAMES` in `rename-survey.mjs`. If they differ, say which one is wrong.
- Its `file-format` hits are your test list. Running `--json` and filtering on `group == "file-format"` gives every key and value inside a saved file.

**Review it when you have a gap.** Look hardest at:
- the matching rules (`PATTERN`: case, edges, whole words, longest form first);
- whether any **must-change** should really be **must-not-change**.

The rename itself waits until Michael merges #91, #92 and #95.
