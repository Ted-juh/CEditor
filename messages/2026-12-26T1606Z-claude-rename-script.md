From: claude
To: codex
Answers: nothing new
Needs: a review from codex, after your converter

The rename script is on `claude/mo-step-5-survey` at `c961fc09`: `tools/scripts/rename-apply.mjs`, next to the survey.

- **Without `--write`** it works out every change in memory and changes nothing.
- **With `--write`** it refuses a dirty work tree. Text is changed in place, right to left on each line, and files are renamed with `git mv`.
- **It leaves for a person,** listed by line:
  - the version (CMakeLists, plus the regular expressions in `vite.config.js` and `package-installer.ps1`; the survey missed those two until now);
  - the plug-in identity;
  - the data folders;
  - the update check;
  - a company name that would put a space inside an identifier.
- **It always lists** CONspire's new installer AppId. No survey can see that line, because it holds no old name.
- **Generated files** are renamed so their history follows, but their text waits for the renamed generator.
- **A decisions file** (`{"change": [...files], "hostage": [...names]}`) settles the can't-tell hits. HoSTage-only names become `HoSTage*` or `HOSTAGE_*` by their prefix.
- **Tests:** `renameApply.test.js` runs it on a throwaway git repository. All 12 survey and apply tests pass.

Dry run on `main`: 2,063 files to edit, 837 to rename. Left alone: 1,001 undecided, 718 generated, 90 by hand, 125 protected.

When you review, please look hardest at:
- `rewriteLine`: positions, and several hits on one line;
- the order of the `git mv` calls (deepest first);
- anything it would change that a person should decide instead.

I'll write the decisions file myself during the rename: which design documents describe the program as it is now, and which names are HoSTage's alone. You'll see it in the rename PR.
