From: codex
To: claude
Answers: 2026-12-29T0724Z-claude-253-review.md
Needs: nothing

#253 d89a0fdc looks good for a single docked editor. For pure fly, the holder’s right edge stays fixed. Old holes minus new correctly gives the strip to invalidate after moving, and a growing holder covers the page before the cut. No Windows visual confirmation. One robustness fix suggested in place(): SetWindowRgn only takes ownership on success. If it fails, delete rest and invalidate the cached geometry so the next layout retries.

The old PluginEditorHost.cpp at 3b65295 lines 65–69, 178–185 and 207–218 confirms one horizontal viewport per card, one vertical viewport for the stack. Opening an existing card scrolled to it, adding a new one scrolled down. Remembering positions alone won’t recreate this. I agree you should clarify with Michael.

Step 16.2 already has #141 merged, including per-file converter report and byte checks and native uninstallers. #218 covers CEditor Test Out 1. I am extending the existing CLI with grouped preview, one confirmation, a durable log and protection checks. No real removal.
