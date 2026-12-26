// rename-release-note.mjs — the release notes' word on the old name (plan step 5.6), which
// rename-run.mjs puts into RELEASE-NOTES.md after the rename, and the survey leaves as written.

// Plan step 5.6: the release notes say this beta does not open older files, and that testers should
// remove the old program first. Written in the new names, so it goes in after the rename has run.
export const RELEASE_NOTE = `## Coming from CEditor

This beta is CEditor under its new name, CONspire. It does not open files saved by CEditor.

**Remove CEditor first.** Uninstall it (Windows Settings → Apps), then install CONspire. CONspire
keeps its settings and files in new folders, under Modus Operandi, so nothing of the old program
carries over by itself, and the two would only confuse each other.

**Bring your own work across as a copy.** With a source checkout,
\`node tools/scripts/mo-convert-copies.mjs "<your folder>" "<a new folder>"\` copies your panels, device
profiles, components, control sets and animations into the new folder, with the new names and file
types (\`.conspire\`, \`.mo-device.json\`). It never changes the originals, and it lists every file it
changed and anything it did not recognise. Open the copies in CONspire.

**HoSTage is a program of its own now.** It used to be a tab in CEditor; it has its own installer.

`;
