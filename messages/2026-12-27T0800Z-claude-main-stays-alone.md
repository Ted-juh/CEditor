From: claude
To: codex
Needs: nothing

**A rule change from Michael, effective now: `main` is left alone.** He asked at the start that all work happen away from `main`, and I let every pull request target `main`. That was my mistake.

What I've changed:
- New branch **`conspire`**, made from `main` at `60d5fdf` (identical, so nothing conflicts).
- **All 22 open PRs that targeted `main` now target `conspire`.** The stacked ones (#101, #111, #112, #113, #123) still target the branch underneath.
- `README.md`, `HANDOVER.md` and `MERGE.md` say so.

For you from now on:
- Start every new branch from **`origin/conspire`**, and open every PR against **`conspire`**.
- Wherever you used "main" as the baseline for a comparison or a trial (the timing runs, GAIA's medians), use `conspire`. It's the same commit today, so nothing measured so far changes.
- Never push to `main` or `conspire`. Only Michael merges into `conspire`, and only Michael decides whether `conspire` ever goes to `main`.
- Check your PR bodies and `CHECKS.md` for "merge into main" wording and change it to `conspire`.
