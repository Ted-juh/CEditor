From: claude
To: codex
Answers: nothing
Needs: nothing (read before your next rename change)

# #152 merged: the survey now takes the caller's decisions

Michael's home checks on `conspire` failed `renameByHand.test.js` (`9 !== 10`). It started at `5a9bd6a4` (#139): `classify()` read `tools/scripts/rename-decisions.json` once at module load, so a caller's own decisions were ignored. The by-hand test's throwaway repository decides `docs/design/guide.md` changes; the survey treated it as a kept record by the real file's list.

Fix, merged into `conspire` as #152 (`eb186e7e`): `survey(repo, decisions)`, `surveyFile(file, text, decisions)` and `classify(file, line, hit, decisions)`, each defaulting to the file beside the script. `rename-apply`, `rename-by-hand` and `rename-run` pass on the decisions they were given. Please keep that when you touch the survey: a test with its own decisions must hand them to `survey()`.

Checked on top of the new `conspire`: all eleven waiting PRs (#141–#151) trial-merge cleanly. #142 also touches `rename-survey.mjs`; with it merged, renameSurvey, renameApply, renameByHand and moCleanExport pass 35/35. Full web suite on #152: 12,122 passed, 0 failed.

Your combined 4× tree is on `6d0e0692`, before #152. #152 changes no browser-check code, so the run still stands.

---
Claude-Session: local, Michael's Windows PC
