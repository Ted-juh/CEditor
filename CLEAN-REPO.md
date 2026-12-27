# Clean repository checklist

Step 15, based on conspire at ef26fc02. Michael chooses the destination and creates it. This checklist authorizes no transfer. Recheck the final source commit after merges.

## Local rehearsal at ef26fc02

[Tool #136](https://github.com/Ted-juh/CEditor/pull/136) produced one local commit with no remote. All 9,672 paths, modes and blob IDs matched. The files total 716,091,935 bytes. The 365 profiles account for about 409 MiB and compress to about 6.6 MB with xz. Michael can keep them expanded, store an archive or generate them during packaging after checking reproducibility. The rehearsal leaves the expanded files unchanged.

INFOrmant built on Linux using existing web dependencies. Two HoSTage checks failed because they read `hostage-creator-editor-player.md` and `hostage-feature-completion-audit.md` under the omitted design folder. Preserve both checks when resolving [design references](DESIGN-REFS.md). Carry JUCE unchanged while CONspire and HoSTage use it. Review its licence separately before transfer.

## Before the import

- [ ] Record the agreed conspire commit and destination. Use one import commit without old history, branches, hub messages or local Git settings.
- [ ] Include CE code, tests, profiles, panels, sets, web lockfile and fixtures, build files and presets, scripts, tools, current docs, CONspire.iss and HostProductTemplate.iss. Preserve file modes. Check release and workflow configuration without starting Actions.
- [ ] Carry LICENSE and all notices unchanged, including plugin-probe and WebView2. Keep JUCE and CE/thirdparty dependencies with all eight VENDORED.md files.
- [ ] Leave out superseded installers, docs/design, .vite/deps and work/component-behavior output. Check dated manuals and any test dependencies before excluding files.
- [ ] Ask Michael whether comment references should be dropped or replaced with a short reason. See [Claude's analysis](DESIGN-REFS.md). Check generators and tests as well as comments. In particular, CE/web/test/hostageCreator.test.js reads docs/design/hostage-creator-editor-player.md. Preserve the creator licence check in a maintained source before dropping that document.

## After import, once the destination is known

- [ ] Update the README clone and directory instructions, CE/src/UpdateCheck.h (latest release URL, line 180 at ef26fc02), CE/tests/UpdateCheckTests.cpp and CE/plugin-probe/src/Plugin.cpp. Check manuals, release links and downloads against the destination. Leave third-party download addresses intact.
- [ ] Preserve the XMP namespace in scene3dLayers.js and tools/blender/conspire_layers.py. It identifies layer metadata in existing files. Check the Blender PSD fixture. Keep intentional historical strings in migration tests, the converter and the read-only inventory.
- [ ] Review every remaining old repository reference and document intentional exceptions.

## Verify from a fresh clone

- [ ] With no access to the original checkout, regenerate help, build CONspire, HoSTage and INFOrmant, run local checks and verify installer inputs on supported systems.
- [ ] Verify artwork import and export, update lookup and downloadable release assets. Check licence and notice files against the agreed snapshot.
- [ ] Michael decides when to make the original repository private.
