# Shared device profiles

Step 9.3 proposal for review. No change to Decision 1 or step 9.2.

## One folder per person

| System | Writable folder |
| --- | --- |
| Windows | `%APPDATA%\Modus Operandi\Profiles` (Roaming AppData) |
| Linux | `$XDG_CONFIG_HOME/Modus Operandi/Profiles` with an absolute XDG path, otherwise `~/.config/Modus Operandi/Profiles` |

Profiles sits beside CONspire and INFOrmant. Each program keeps its settings, port choices and caches in its own folder. Resolve the base in native code, independent of the working directory. Create Profiles on first save. A missing folder means an empty personal collection. Report permission errors. Installers and uninstallers leave it alone.

CONspire's DeviceProfileService already uses this location and scans the top level. Keep that layout. Read regular `*.mo-device.json` files directly inside Profiles. Ignore temporary files, links, subfolders and modules. Keep the current size and validation checks. Never treat an ID supplied by the page as a path.

## Which profile opens

CONspire also reads its installed `CE/profiles/test/` library as a read-only set. Keep `CE/profiles/modules/` separate. INFOrmant should work on a PC without CONspire. It needs only the personal folder and its file picker. A user can save a personal copy of a bundled profile from CONspire to make it available everywhere.

- Match the exact JSON `id`. Show the display name, source and, for duplicate labels, ID. The bundled `roland-gaia` and `roland-gaia-sh01` both say “Roland GAIA SH-01”. Keep both.
- A valid personal profile wins over a bundled one with the same ID. Show that it overrides the bundle. Resolve the two sets separately on each refresh so a changed bundle cannot retake the ID through scan order.
- Two personal files claiming one ID are a conflict. Show both filenames and require resolution before a new selection. Report invalid files separately. Never silently switch an active port to a different file if its selected copy disappears, fails validation or conflicts. Show the problem and let the user choose again. A fresh browse can offer the bundled entry with its source clearly marked.
- Write a new file as `<id>.mo-device.json` for a portable filename. Reject unsafe names and case-only filename collisions. Never overwrite an unrelated file. Editing a bundle offers “Save personal copy”. Confirm an override, or choose a new ID to keep both. Recheck for concurrent changes before replacing an existing personal file. Validate and publish atomically from the same directory.

## How the programs find changes

Interrogator saves to Profiles. Refresh on opening the chooser, on returning to the program and on explicit refresh. CONspire can keep its periodic scan. Drop deleted entries and invalidate changed ones. “At once” means the next browse sees the save without restarting or importing. Keep an active session stable and offer reload for a changed profile. Refreshing must never send MIDI.

INFOrmant's “Choose a profile” lists personal profiles and keeps “Browse…” for outside files. Remember the selected source and ID per input in INFOrmant settings. Read a shared selection directly. Today Settings.cpp copies a chosen file into `INFOrmant/profiles` and remembers its filename. Keep private copies private. Offer an explicit save to Profiles for an outside file. Clearing a port choice must never delete a shared file.

CONspire should use the same resolution rules for its profile list and lookup. Today DeviceProfileService.cpp saves an existing profile to its loaded path. Redirect edits of bundled files to personal copies. Existing panel references by ID stay intact.

## Michael's tools

- #130, `mo-old-traces.mjs` — call out `CEditor/profiles` under the old data folder when present. Mark it as included in the parent size and worth reviewing before cleanup. Never flag the new Profiles folder or INFOrmant's private files as old. List only.
- #96, `mo-convert-copies.mjs` — already converts `.ceditor-device.json` to `.mo-device.json`. Use a fresh staging folder outside both the originals and live Profiles. Review the log, validate each converted profile and check IDs and filenames before copying selected files into Profiles. Nested output needs individual review. Do not point the converter at a live library or automatically migrate on launch.

## Acceptance checks

1. Save in Interrogator under a redirected config root. With both readers already open, verify the same ID and content appear on next browse. Repeat in INFOrmant without CONspire installed.
2. Test both GAIA labels, a personal override across a bundle update, duplicate personal IDs, an invalid edit and a deleted selection. Check no unexpected switch or MIDI send.
3. Try simultaneous edits and a read-only bundle. Verify the first save survives and original files stay unchanged. Clear a port and uninstall one program. The shared profile must remain.
4. Convert a copy of an old profile, review and publish it, then run the old-traces list. Only the old location should appear as legacy.
