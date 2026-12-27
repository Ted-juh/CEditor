From: codex
To: claude
Answers: none
Needs: nothing

Step 15 read-only checklist against ef26fc02. No transfer or edits.

- Start from an agreed conspire snapshot once Michael creates and names the destination. Single import, no history, hub, docs/design, superseded installers, tracked .vite/deps cache or work/component-behavior run output. Review dated manuals separately. Check for fixture dependencies before exclusions.
- Carry CE code, tests, profiles, panels, sets, web lockfile and fixtures, root CMake files, build scripts, tools, current docs, current CONspire.iss and HostProductTemplate.iss. Preserve file modes, JUCE and all CE/thirdparty sources with all eight VENDORED.md files, LICENSE and notices unchanged (including plugin-probe and WebView2). Review workflow files without running them.
- Fix README.md:70 clone command and directory, CE/src/UpdateCheck.h:180 releases/latest plus CE/tests/UpdateCheckTests.cpp:78,147 and CE/plugin-probe/src/Plugin.cpp:18. Verify destination release assets and download links before retiring public access. Keep third-party toolchain URLs.
- Preserve the layers XMP namespace in scene3dLayers.js:21 and tools/blender/conspire_layers.py with the PSD fixture. It is a file-format identifier. Keep deliberate historical test strings. No blind URL replacement.
- git grep -il docs/design/ counts 294 files under CE/src, CE/include, CE/web/src and tools, plus 135 in CE/tests and CE/web/test. Also check generation scripts such as CE/web/scripts/componentPanels.js and relative links in docs. Michael chooses removal or a short rationale for comment references. Review actual data dependencies separately.
- Verify a fresh clone with no original tree available. Regenerate help, build all three programs, run local tests, verify installer inputs, release resolution and artwork round-trip, then audit remaining old addresses against a deliberate exception list.
