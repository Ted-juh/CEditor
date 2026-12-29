# Licence audit (2026-12-29)

Michael: "I just want to be sure that NO code is left behind from JUCE or any other open source
repositories. I don't want to get into trouble." Split in
[messages/2026-12-29T1240Z-claude-licence-audit-split.md](messages/2026-12-29T1240Z-claude-licence-audit-split.md).
Base: `conspire` at `f10a7090`.

## Claude

Done 2026-12-29 on `conspire` `f10a7090`. C, C++ and Objective-C++ under `CE/` (666 files), outside
`CE/thirdparty/`.

### 1. No code copied from JUCE, choc, libremidi or clap-juce-extensions

A machine comparison, no reading by eye (`tools/licence-audit/`): every token sequence of our files
against JUCE 8.0.7's modules (`main` `60d5fdf7`, 2,600 files, including the SDK copies inside
JUCE), choc (`f5bafcb5^`), libremidi (`fbc1b0ab^`) and clap-juce-extensions (`8852bb64^`).

- **Names kept** (a verbatim copy), 15-token windows: 37 runs in all. The longest piece of real
  code is 57 identifiers: the list of VST3 SDK `#include`s in `CE/plugin-probe/src/vst3/Vst3.h`,
  which JUCE also includes. Everything else is under 25: an `#include` list, a hex-digit function,
  a sort by time stamp, the twelve note names.
- **Names replaced** (a copy with names changed), 30-token windows, repeating lists left out: the
  longest match is 67 tokens (about four lines), each against an unrelated JUCE file (Android
  accessibility, Oboe's flow graph): shared C++ shape, not copying.
- The long number runs are tables from public standards, not from JUCE: SHA-256's round constants
  (FIPS 180-4) in `core/licensing/src/Sha256.cpp`, JPEG's zigzag order (ITU T.81) in
  `core/image/src/Jpeg.cpp`, Deflate's length tables (RFC 1951) in `core/image/src/Inflate.cpp` and
  `core/perf/src/ScoreFiles.cpp`, the primes below 200 in `core/licensing/src/Rsa.cpp`.
- No file outside `CE/thirdparty/` carries someone else's copyright or licence header (the four
  web files that mention one are Codex's half).
- The `JUCE/` folder is gone from `conspire`. "juce" is left in 104 files: docs, the `CheckNoJuce`
  tests, comments. No code.

**Low risk, Michael decides:** about 400 class and function names still follow JUCE's (the port
kept JUCE-shaped interfaces): `MidiMessage`, `MidiBuffer`, `AudioBuffer`, `MidiMessageSequence`,
`MidiMessageCollector`, `isPositiveAndBelow`, `addIfNotAlreadyThere`, `setValueNotifyingHost`,
`getStringAttribute`, `ScopedValueSetter`... The code behind them is our own (above). Names and
interfaces are not protected in the EU (CJEU, SAS Institute v WPL, 2012), but renaming the
most recognisable ones would make "nothing from JUCE" plain to anyone who looks.

### 2. Third-party code built into the programs

| What | Where | Licence | Built into | Problem? |
|---|---|---|---|---|
| **Ableton Link 3.1.3** (+ Asio) | `thirdparty/ableton-link` (archive) | **GPL v2 or later** (Asio: Boost) | **HoSTage** (`hostage_link`, always linked) | Fine while HoSTage is AGPL. **Not** fine for a closed-source HoSTage: then Ableton's proprietary Link licence, or Link out |
| QuickJS-ng | `thirdparty/quickjs` | MIT | CONspire, the exported player, HoSTage scripts | notice needed |
| VST3 SDK 3.8 (interface headers only) | `thirdparty/vst3sdk` | MIT (Steinberg relicensed 2025) | HoSTage worker, exported VST3 | notice needed |
| CLAP headers | `thirdparty/clap` | MIT | HoSTage worker, exported CLAP | notice needed |
| LV2 headers | `thirdparty/lv2` | ISC | HoSTage worker, exported LV2 | notice needed |
| SQLite | `thirdparty/sqlite` | public domain | HoSTage | none |
| WebView2 SDK loader | `thirdparty/webview2` | Microsoft BSD-style | every program on Windows | notice needed |
| Lua 5.x, sol2 | FetchContent (`core/scripting`) | MIT, MIT | CONspire, player, when Lua scripting is on | notice needed |
| CPython | system install, `CONSPIRE_PYTHON` (off by default) | PSF | only when built with Python | notice if shipped |

No GPL/LGPL/AGPL code other than Link; nothing "non-commercial"; nothing without a licence.

### 3. Notices that do not ship yet

`CE/web/src/CE_Application/utils/legalNotices.js` (About, Export tab) names only QuickJS and WebView2.
Missing: VST3 SDK, CLAP, LV2, Lua, sol2, Ableton Link (with where to get its source), Asio. Only
HoSTage writes `Link-Licenses.txt` beside itself. The exported plug-ins carry no notice file.

### 4. The repository's own licence

`LICENSE` is still **AGPL v3**, chosen in July 2026 only because JUCE forced it
(`docs/license-decision.md`), and the About box and Export tab still tell users an exported plug-in
inherits the AGPL. With JUCE gone, that choice is Michael's again (code by Michael, Claude and Codex
only). Copies already published stay AGPL for whoever has them.

### For Michael

1. **Licence of CONspire, HoSTage and exported plug-ins:** keep AGPL v3, or change? (Affects 2 and 3.)
2. **Ableton Link in HoSTage:** keep (fine under AGPL), ask Ableton for its proprietary licence, or
   take Link out, if HoSTage is to be closed-source.
3. Then Claude adds the missing notices (one notices file per program and per exported plug-in) and,
   if wanted, renames the most JUCE-like class names.

## Codex

**Hold release clearance.** At `conspire` f10a7090 I found third-party code and missing notice delivery paths. I found no positive evidence of copied JUCE in the web sources. This does not establish independent authorship or clear the rights to every asset. No program changes made.

### What needs to change

1. **Windows CONspire ships the build machine's Node.** `tools/scripts/package-installer.ps1` 249–263, 325 stages only node.exe into tools/node. `tools/installer/CONspire.iss` 76 installs it. Pin the runtime, copy its matching complete LICENSE (MIT and bundled dependencies), check the installed result or use a system dependency. Check Microsoft redistribution rights for the actual VC++ and WebView2 offline installers (CONspire.iss 82–83, HostProductTemplate.iss 93–94, INFOrmant.iss 74–75). The WebView2Loader text there covers the loader alone.
2. **Ship web notices with each recipient.** `CE/web/src/CE_Application/utils/legalNotices.js` lists QuickJS-ng and WebView2Loader. `vite.informant.config.js` reads only WebView2Loader. Even INFOrmant embeds Svelte and esm-env. See package list below. Preserve copyright, permission, licence, attribution and applicable NOTICE files. Include TypeScript ThirdPartyNoticeText.txt and Lucide's full LICENSE (ISC plus Feather MIT). Some banners may survive bundling. I found no complete notice set in staging. Add the texts to the actual installed pages, embedded player and host, exported templates and standalone distributions. Check offline after install and after export. `CE/web/scripts/embed-web.mjs` follows reachable files from player and host, so a loose file in dist alone can be missed.
3. **Account for embedded libraries separately.** In `CE/web/src/CE_Application/utils/pdfArtwork.js` 151–152 the PDF.js decoders require the four matching pdfjs-dist/wasm/LICENSE_{JBIG2,OPENJPEG,PDFJS_JBIG2,PDFJS_OPENJPEG} files (PDFium BSD-3, OpenJPEG BSD-2, Mozilla Apache and BSD). `utils/manualOcr.js` 16–20 takes worker.min.js without its .LICENSE.txt sidecar (buffer, regenerator-runtime and zlib.js MIT, ieee754 BSD-3). Include their full terms, verify Tesseract core, Leptonica and English trained data against upstream. The data wrapper's MIT tag alone cannot clear the model. Check the WASM payloads for HarfBuzz, WOFF2/Brotli, QuickJS and Lua against their build sources. Three's meshoptimizer decoder is MIT and Google Draco Apache-2.0. Keep their own notices alongside Three's.
4. **Fonts and icons.** `CE/web/src/assets/fonts/` has 11 OFL texts and 46 WOFF2 files. panelFonts.css identifies SIL OFL 1.1. Carry the texts with distributed faces, including embedded subsets, and check reserved names when modifying. `generated/googleIconNames.js` credits google/material-design-icons. `utils/googleIcons.js` fetches Material Symbols SVGs on demand. Preserve Apache-2.0 terms and change notices when exporting those assets. Verify rights separately for user-imported fonts and art.
5. **Repository cleanup.** Remove the 23 tracked `.vite/deps` cache entries in a later approved pass and ignore the root cache. Generated Svelte, TypeScript, Lucide, Wasmoon and runtime code plus maps are redistributed in source checkouts. `work/component-behavior` has a screenshot, three .conspire files and results.json, apparently local test output. No third-party library identified there. No installer path found for either root directory.

### Source and exported runtimes

- **Confirmed vendored code outside CE/thirdparty.** `tools/scripts/nativeHandlers/csharp/hosting/{hostfxr.h,coreclr_delegates.h}` carry .NET Foundation MIT headers. genCsharp.mjs 73–79 copies both verbatim. The Windows installer stages all of tools/scripts at package-installer.ps1 211. Record the upstream version and ship the full .NET MIT text with source, installer and generated projects, or resolve the headers from the SDK. A two-line licence reference alone is insufficient.
- **Export paths can redistribute more than the toolchain.** Check source builds separately from copy-only templates (exportValidation.mjs 11). `tools/scripts/export-panel-vst3.mjs` 173–210 copies CPython and standard library parts. Carry PSF and actual bundled library notices. At 269–297 it copies enabled third-party scripting modules. Require provenance and redistribution permission per module and carry its terms, otherwise exclude it from a distributed export. `nativeHandlers/csharp/genCsharp.mjs` describes self-contained CoreCLR, so retain runtime LICENSE and third-party notices. `nativeHandlers/java/genJava.mjs` 158–169 describes shipping a jlink JRE. Keep legal/ and provide corresponding source or a compliant offer for redistributed GPL components. The Classpath exception does not waive obligations on the JRE itself. Check GCC runtime exceptions for the static flags in cpp/moduleCommand.mjs 26. `tools/scripts/lib/lv2.mjs` 75 hardcodes AGPL-3.0 metadata. Include this in any future licence decision.

### Other distribution paths

- `tools/scripts/package-installer.ps1` 200–244 stages scripts, toolchain definitions, the Blender add-on and Figma plugin. `tools/toolchains/manifest.json` and provision.mjs, together with CONspire.iss 98–101 describe separate downloads of llvm-mingw 20260616 (Apache with LLVM exception and mixed MinGW terms), Ninja 1.12.1 (Apache-2.0), Python 3.13.1 (PSF plus bundled terms), .NET 10 (Microsoft script, SDK has mixed terms), Temurin 21.0.5+11 (GPLv2 with Classpath exception). Retain upstream legal directories. Recheck source obligations before mirroring binaries or distributing runtimes with generated handlers. A compiler download alone does not set the editor licence.
- `tools/blender/conspire_layers.py` imports bpy at 139 and ships as source. I found no explicit standalone licence grant there. Confirm a GPL-compatible grant for this add-on before any proprietary relicensing or omit it. Blender itself is not staged. Check the separate grant for `tools/figma-plugin/` too.
- `tools/scripts/package-suite-linux.sh` 28, 62–70, 101–114 stages QuickJS terms, three dist directories and profiles. GTK/WebKit are system links, Node a package dependency with templates. `package-hostage-linux.sh` conditionally copies Link terms. `tools/macos/package.sh` copies the built HoSTage app. Check its resources before signing. See Claude's Link finding.

### Data and provenance

- Scanned Git blobs for provenance markers across CE/web/src, tools, docs, work, CE/panels (371 files), CE/profiles (366) and CE/sets (79). No JUCE text hit in web/src. `scrub/JuceScrub.svelte` is absent. `scrub/ScrubControl.svelte`, dragScrub.ts and its action implement pointer behaviour in the page. The tools hit is a comment about the no-JUCE test in build-informant.ps1. `utils/svgPanelImport.js` credits a VCV Rack naming convention. No demonstrated code copy. This was a provenance scan, without opening JUCE sources or comparing against every external project.
- All 79 set files identify CONspire and MIT. Include a matching copyright and MIT text with the sets. `CE/web/test/fixtures/ctrlr-minimal.panel` explicitly describes a hand-built fixture. No community .panel or manual PDF found. `tools/profiles/README.md` 155–181, 263 onward describes extracting facts and using midi.guide (CC BY-SA 4.0) only for cross-checking. `docs/device-profile-library.md` describes manufacturer examples. Preserve source references, verify free text, tables and database rights before release. No evidence here that a whole manual ships.
- `tools/installer/CONspire.iss` 59–69 includes profiles, sets and showcase panels. `CE/web/scripts/showcaseCollections.js` links the generators. Song Book documents original drawings with no lyrics. Film Festival deliberately references title sequences. Review visual similarity, brand marks and permission records before distribution. 48 panel files contain image data URLs. A text scan cannot clear those images, docs/media, docs/design, the SH-201 texture, screen/knob_strip.png or logos. Record creator/source and rights or replace uncertain items. No data:audio/ hit in panels.

### Web packages by entry at f10a7090

Four local Vite builds, seven HTML entries. I followed Rollup chunk imports and dynamic imports from each entry and counted node_modules with rendered code, including font workers separately. All 48 distinct package versions and declared licences matched the installed metadata and CE/web/package-lock.json. Main is the CONspire editor. Read all rows containing the page. For dist-embed take the player and host union plus referenced assets and workers. No copyleft npm label found among these 48. Labels alone do not cover nested code or assets.

| Entries | Packages and declared terms |
|---|---|
| forger font worker, forger, interrogator font worker, interrogator, main font worker, main, player | **Apache-2.0** @swc/helpers@0.5.23, comlink@4.4.2<br>**MIT** base64-js@1.5.1, brotli@1.3.3, clone@2.1.2, dfa@1.2.0, fast-deep-equal@3.1.3, fontkit@2.0.4, harfbuzzjs@1.6.2, restructure@3.0.2, tiny-inflate@1.0.3, unicode-properties@1.4.1, unicode-trie@2.0.0, woff2-encoder@2.0.0<br>**0BSD** tslib@2.8.1 |
| forger, main, player | **Apache-2.0** @endo/cache-map@1.1.0, @endo/env-options@1.1.11, @endo/immutable-arraybuffer@2.0.0, ses@2.3.0<br>**MIT** @jitl/quickjs-ffi-types@0.32.0, @jitl/quickjs-wasmfile-release-sync@0.32.0, animejs@4.5.0, gifuct-js@2.1.2, js-binary-schema-parser@2.0.3, paper@0.12.18, paperjs-offset@2.2.1, quickjs-emscripten-core@0.32.0, rbush@4.0.1<br>**ISC** quickselect@3.0.0 |
| forger, main, player, host | **MIT** @floating-ui/core@1.8.0, @floating-ui/dom@1.8.0, @floating-ui/utils@0.2.12, wasmoon@1.16.0 |
| forger, main | **MIT** ag-psd@34.2.6, three@0.186.1<br>**MIT+Zlib** ag-psd/node_modules/pako@2.1.0 |
| forger, interrogator, main, player, host, help | **MIT** clsx@2.1.1<br>**ISC** lucide-svelte@1.0.1 |
| forger, informant, interrogator, main, player, host, help | **MIT** esm-env@1.2.2, svelte@5.56.0 |
| forger, interrogator, main, player | **MIT** fflate@0.8.3<br>**Apache-2.0** typescript@6.0.3 |
| forger, interrogator, main | **Apache-2.0** pdfjs-dist@6.4.299 |
| interrogator, main | **MIT** @tesseract.js-data/eng@1.0.0<br>**Apache-2.0** tesseract.js-core@7.0.0, tesseract.js@7.0.0 |
| main | **MIT** acorn@8.17.0, luaparse@0.3.1 |

Used a temporary source snapshot, existing dependencies, symlink preservation and in-memory output. Main and Forger used esbuild minification. INFOrmant and Interrogator were inspected unminified. This checks bundle reachability, not final installer contents. Before release compare against packaged files and the compressed dist-embed manifest. Obtain matching upstream licence texts for fontkit, dfa, brotli and @tesseract.js-data/eng where the installed package root lacks a standalone licence file. No Windows installer or generated runtime was run.
