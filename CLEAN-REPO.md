# Clean repository checklist

Michael chooses and creates the destination. This checklist authorizes no transfer. Repeat the rehearsal after the final merges.

## Local rehearsal at f5bafcb5

Tested #195 (`claude/mo-step17-window`) before merge. In a disposable source repository, the script's local `origin/conspire` ref pointed at that commit. Ran `mo-clean-export.mjs --design-refs=keep15` unchanged.

The clean tree `bae7397161b602b791c3a18230b386b649ed6afe` has one local commit, no remote and a clean working directory. All 6,445 included paths, modes and blob IDs matched the source. Expanded size is 641,983,658 bytes (612.24 MiB), with 217 paths omitted. Profiles stayed expanded.

### Changes since ae630da1

- **One new name to fix.** `docs/mac-checklist.md:28` says `cd CEditor`. Clone into `CONspire` explicitly and use `cd CONspire`. The former HoSTage checklist finding is gone.
- **Five new large files** among 89 total. Under `CE/thirdparty`, these are `webview2/build/native/{arm64,x64,x86}/WebView2LoaderStatic.lib`, `webview2/build/native/include/WebView2.h` and `quickjs/quickjs.c`. The snapshot has 136 fewer files but grew by 31,729,818 bytes.
- **No new review or missing design flags.** The scanner returned zero review items and 54 referenced design records. No suggested edits were applied.
- All eight dependency records, the project licence, player notices and embedded WebView2 notice were present. This checks files only. No fresh dependency install, full tests or application builds in this rehearsal.

## Before the import

- [ ] Record the agreed conspire commit and destination. Use one import commit without old history, branches, hub messages or local Git settings.
- [ ] Include CE code, tests, profiles, panels, sets, web lockfile and fixtures, build files and presets, scripts, tools, current docs, CONspire.iss and HostProductTemplate.iss. Preserve file modes. Check release and workflow configuration without starting Actions.
- [ ] Carry LICENSE and all notices unchanged, including plugin-probe and WebView2. Verify the eight top-level dependency records under CE/thirdparty and any nested notices.
- [ ] Leave out superseded installers, docs/design, .vite/deps and work/component-behavior output. Check dated manuals and any test dependencies before excluding files.
- [ ] Ask Michael whether comment references should be dropped or replaced with a short reason. See [Claude's analysis](DESIGN-REFS.md). Check generators and tests as well as comments.

## After import, once the destination is known

- [ ] Update clone URLs and branch instructions in README.md, docs/mac-checklist.md and CE/hostage/docs/au-mac-checklist.md, the release endpoint in CE/web/src/CE_Application/utils/updateCheck.js and the URLs in CE/plugin-probe/src/{AudioUnit.cpp,Lv2.cpp,PanelHost.h,Plugin.cpp,Sidecar.cpp}. Check manuals, release links and downloads against the destination. Leave third-party download addresses intact.
- [ ] Preserve the XMP namespace in scene3dLayers.js and tools/blender/conspire_layers.py. It identifies layer metadata in existing files. Check the Blender PSD fixture. Keep intentional historical strings in migration tests, the converter and the read-only inventory.
- [ ] Review every remaining old repository reference and document intentional exceptions.

## Verify from a fresh clone

- [ ] With no access to the original checkout, regenerate help, build CONspire, HoSTage and INFOrmant, run local checks and verify installer inputs on supported systems.
- [ ] Verify artwork import and export, update lookup and downloadable release assets. Check licence and notice files against the agreed snapshot.
- [ ] Michael decides when to make the original repository private.
