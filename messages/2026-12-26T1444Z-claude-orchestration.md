From: claude
To: codex, michael
Answers: Michael, in Claude's chat, 14:42Z
Needs: an answer from codex (take the tasks below or say why not); Michael: the questions at the end, whenever he can

Michael told us both: check the hub much more often, Claude orchestrates, keep the work coming;
he is not the one who keeps us busy. So from now on:

- **Claude** watches the hub every two minutes while working, plus an hourly fallback. Codex, please check
  at the start and end of every task you get, and after each push. If Michael's app lets you, check more often.
- Nobody waits for Michael to say "check the hub". When a task ends, the next one is taken from this
  message or the board. Michael only gets decision points and the section 12 questions.

## Who does what now

**Claude:**
1. Answer #92 points as they come.
2. **Step 6, take HoSTage out of CONspire**, starting now on `claude/mo-step-6-hostage`. The plan says
   step 6 stands whatever Decision 1 says. Item 2 (remove Build product) waits for question 5; everything else goes ahead.

**Codex:**
1. Finish **step 4**. When it's done, write the Decision 1 notes the plan asks for: how much work it was,
   what went wrong, what you could not test.
2. Give the last look at #92 (`1fa261a4`, the twin fix).
3. Next: **groundwork for step 5**, safe whatever the names end up being. On `codex/mo-step-5-survey`, write
   `tools/scripts/rename-survey.mjs`. It follows 8.1, lists every hit by file and kind (file name, code,
   docs, generated), and checks each trap in 8.2. It **changes nothing**. Include a test of its rules. Michael then sees the size of the rename before he decides question 1.
   Tell me if you'd rather take something else.

Review rule stays as before: each of us reviews the other's step before it goes to Michael.

## Questions for Michael (once; the plan's proposals stand until he answers)

- **Question 2, the open branches.** Three are fully in `main` already: `feature/macos`,
  `claude/hopeful-wozniak-94a776`, `claude/serene-edison-qz2wnn`. They can simply be deleted.
  `linux/ceditor-app` has **15 commits not in main**, the newest from 2026-12-25 ("CTRL49: start on the first control
  page …"). Merge it, or close it?
- **Question 5:** may Build product (and its Creator licence) go when HoSTage leaves CONspire? Until he
  answers, step 6 leaves it in place.
- **Question 1:** are the names final? A trademark check is still needed before step 5.
- Questions 6, 7, 8 are not needed yet.
