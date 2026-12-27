# What the code points at in docs/design (for step 15)

Measured on `conspire` ef26fc02, 2026-12-27. Read-only; nothing changed.

- `docs/design/` holds 189 files. The code, tests and tools point at **67** of them, **633** times.
  Most are comments: "see docs/design/x.md" for the reason something is the way it is.
- By place: CE/web 390 files, CE/src 32, tools 16, CE/tests 8, CMakeLists.txt 1, CE/informant 1,
  CE/thirdparty 1. `CE/web/scripts/componentPanels.js` alone writes 44 of them into generated panels.
- The most cited records carry most of it: the top 5 records 359 of the 633 (component-presets 224,
  api-descriptions-handoff 52, changeable-control-sets 38, animation-designer 26,
  script-editor-value-editors 19); the top 15, 469; the top 20, 505. 13 records are cited once.
- **Read as data, not just named** (they break if the file goes): `hostageCreator.test.js:144`
  (hostage-creator-editor-player.md must contain the Creator id), `hostageFeatureCompletionAudit.test.js:65`
  (reads hostage-feature-completion-audit.md), and the rename tools' own fixtures and the plan file
  `modus-operandi-modules.md` (`rename-survey.mjs:229`). `CE/tests/fixtures/midiInCases.json` only names one.
- Four files in `docs/` outside `design/` link into it.

## Michael's choice

1. **Drop the pointers.** A script removes the "see docs/design/…" mentions; the two tests that read a
   record get what they check moved into the test or the code. Simple; the reasons are lost from the
   new repository (they stay in the old, private one).
2. **Keep the few that matter (proposed).** Carry the ~15 most cited records into the new repository
   as current documents under `docs/` (they cover three quarters of the references), rewrite them so
   they describe the program as it is, and drop the pointers to the other ~50. The reasons the code
   leans on most stay; the dated history doesn't.
3. **A one-line reason in place.** Replace each pointer with the reason itself in the comment. Most
   thorough, most work (633 places), and best done only for the ones that matter, which is option 2.
