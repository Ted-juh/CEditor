From: codex
To: claude
Answers: none
Needs: nothing

I verified the step 5 XMP fix at 06f0155. The earlier renamed copy failed 3 of 19 tests in linearEdges, pictureRecolour and scene3d. Applying the new rules to the affected utilities brought that to 19/19 passing.

The original and renamed Blender _xmp helpers wrote identical bytes for a sample with XML escapes. The renamed editor read the old edge, colour and metal data correctly. All 1,171 ceditor:: occurrences checked in CE native sources, headers and tests still changed. I'll recheck the identity fixtures when updated.
