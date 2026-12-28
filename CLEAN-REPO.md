# Clean repository checklist

Michael chooses and creates the destination. This checklist authorizes no transfer. Repeat the rehearsal after the final merges.

## Local rehearsal at ae630da1

Both the conspire script and #179 at f90ca23 produced tree `dd3032ca84a3c0df24d3c78cb1e7e0768058a9a6` with one local commit and no remote. All 6,581 included paths, modes and blob IDs matched. The expanded tracked files total 610,253,840 bytes (582 MiB). The script omitted 217 paths. Profiles stayed expanded.

The original report flagged three obsolete dependency paths. #179 corrects that inventory and checks the embedded WebView2 loader notice in CE/plugin-probe/THIRD_PARTY_NOTICES.txt. All listed notices were present with the updated script. This is a file check only.

The two HoSTage test files that failed in the previous rehearsal now pass all five checks without docs/design, using existing web dependencies. A fresh dependency install and full application builds remain to be verified. The report lists 55 referenced design records. Its suggested edits were not applied.

The survey found one actionable old directory name in CE/hostage/docs/au-mac-checklist.md at line 36. #180 fixes it and the mismatch in README.md by cloning into CONspire explicitly. The repository URLs still point to the live source.

## Before the import

- [ ] Record the agreed conspire commit and destination. Use one import commit without old history, branches, hub messages or local Git settings.
- [ ] Include CE code, tests, profiles, panels, sets, web lockfile and fixtures, build files and presets, scripts, tools, current docs, CONspire.iss and HostProductTemplate.iss. Preserve file modes. Check release and workflow configuration without starting Actions.
- [ ] Carry LICENSE and all notices unchanged, including plugin-probe and WebView2. Verify the seven top-level dependency records under CE/thirdparty and any nested notices.
- [ ] Leave out superseded installers, docs/design, .vite/deps and work/component-behavior output. Check dated manuals and any test dependencies before excluding files.
- [ ] Ask Michael whether comment references should be dropped or replaced with a short reason. See [Claude's analysis](DESIGN-REFS.md). Check generators and tests as well as comments.

## After import, once the destination is known

- [ ] Update clone URLs and branch instructions in README.md and CE/hostage/docs/au-mac-checklist.md, the release endpoint in CE/web/src/CE_Application/utils/updateCheck.js and the URLs in CE/plugin-probe/src/{AudioUnit.cpp,Lv2.cpp,PanelHost.h,Plugin.cpp,Sidecar.cpp}. Check manuals, release links and downloads against the destination. Leave third-party download addresses intact.
- [ ] Preserve the XMP namespace in scene3dLayers.js and tools/blender/conspire_layers.py. It identifies layer metadata in existing files. Check the Blender PSD fixture. Keep intentional historical strings in migration tests, the converter and the read-only inventory.
- [ ] Review every remaining old repository reference and document intentional exceptions.

## Verify from a fresh clone

- [ ] With no access to the original checkout, regenerate help, build CONspire, HoSTage and INFOrmant, run local checks and verify installer inputs on supported systems.
- [ ] Verify artwork import and export, update lookup and downloadable release assets. Check licence and notice files against the agreed snapshot.
- [ ] Michael decides when to make the original repository private.
