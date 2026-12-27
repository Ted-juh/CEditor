# CLAP export (and the rest of the format map)

The exported player ships as a `.clap` alongside the `.vst3` (and the standalone). JUCE has no
native CLAP support, so the format is produced by the vendored
[clap-juce-extensions](../CE/thirdparty/clap-juce-extensions/VENDORED.md) wrapper around the same
`CONspirePlayerVST` target — same PlayerHost, same panel, same WebView UI; only the host-facing
shell differs.

## How it's wired

- **CMake**: `CONSPIRE_CLAP` (default ON) adds the vendored wrapper and calls
  `clap_juce_extensions_plugin` on `CONspirePlayerVST`, creating the `CONspirePlayerVST_CLAP`
  target. The plugin identity is `CE_CLAP_ID` — a freeform reverse-DNS string, so per-panel
  uniqueness needs no 4-char-code hashing.
- **Identity**: `exportIdentity.js` / `PanelExportIdentity.h` derive
  `com.<vendor-slug>.<name-slug>.<guid-hash>` from the panel GUID (shown read-only in
  Panel Properties → Export → Identity; pinned by `test/exportIdentity.test.js` on the web side
  and `PanelExportIdentityTests.cpp` on the native side).
- **Export pipeline**: `tools/scripts/export-panel-vst3.mjs` builds the CLAP target unless the
  panel's Export settings say `exportClap: false` (Panel Properties → Export → Formats), then
  copies `<name>.clap` to `export-out/`. No C++ bridge changes — the setting rides in the panel
  document like every other export setting.
- **Features**: the plugin declares CLAP features `utility, external` — a controller surface for
  outboard gear, not an audio processor.

## Who can load it

Windows hosts with CLAP support: Bitwig, Reaper, FL Studio (and other CLAP hosts). Cubase, Live,
and Studio One do not host CLAP — for those, the VST3 remains the door. CLAP is additive.

## Without a compiler

The installed app has no compiler, so it cannot bake `CE_CLAP_ID` into a fresh build. Instead it
ships one prebuilt **template** `.clap` (`-DCONSPIRE_TEMPLATE_PLAYER=ON`) and copies it per panel,
the way it does the VST3:

- The template fills its descriptor — id, name, vendor, version — at `clap_entry.init` from the
  `.conspire` beside the module (`CE/src/Export/ClapSidecarIdentity.h`, a few lines patched into the
  vendored wrapper). The id is `deriveIdentity(...).clapId`, the one a compiled export of the same
  panel bakes, so a session saved against either finds the plugin.
- A `.clap` is one file in a folder every CLAP shares, so each export is a folder of its own:
  `<Name>/<Name>.clap`, `panel.conspire` and `CE/profiles/`. Hosts search CLAP folders recursively.
- The vendor is one place the two templates differ: the CLAP's comes from the panel; the VST3's
  class entry does too, but its factory vendor is baked in (`CE_VST_COMPANY_NAME`, default
  `Modus Operandi`, the same fallback the exporters use) and that is the one a JUCE-based host shows.
- The LV2 template goes the same way (`CE/src/Export/Lv2SidecarIdentity.h`), with one difference:
  its Turtle files are not copied but written again per export by `juce_lv2_helper` over the copied
  binary with the panel beside it, so they carry the panel's URI and parameters. Off Windows the
  helper needs a display (`DISPLAY`, or Xvfb). A template `.lv2` without its panel keeps the
  compiled `urn:conspire:default`, since the template build writes its own manifests that way.
- A template with no panel beside it reports **zero** plugins, never the template's own identity —
  otherwise every stray copy would be the same plugin to a host.
- On Windows the wrapper had no `DllMain`, so JUCE took the host's executable for the module and
  looked for the panel beside the DAW. `clap_init` now hands JUCE the module's own handle first.
- The descriptor is read while a host scans, so only the panel's first members are read
  (`topLevelMembers` in `PanelIdentitySidecar.h`): building the whole 94 MB GAIA panel took the
  scan to 1.2 s, which clap-validator flags; reading its head takes 5 ms. The VST3 template uses
  the same reader.

Verified on Linux 2026-10-01 with the GAIA panel: the template exported as a CLAP folder passes
clap-validator (33 passed, the two warnings in [plugin-validation.md](plugin-validation.md)),
reporting `com.modus-operandi.roland-gaia-sh-01.69eedf81` under the panel's name; the bare template reports
0 plugins; the VST3 from the same template passes pluginval. That run also found the Linux VST3
export had never loaded: the exporter renamed the module inside the bundle on Windows only.

## The other formats

The policy is "every format reachable without a third-party gate ships":

- **LV2** — free with JUCE, so it builds by default too (`CONSPIRE_LV2`, per-panel URI
  `urn:conspire:<clapId>` via `CE_LV2_URI`, toggle in Export → Formats). Windows LV2 hosts are
  rare; this is mostly future-proofing for a Linux build.
- **AU** — declared in `FORMATS` behind `if (APPLE)`, so it costs nothing today and produces a
  real target the day a macOS port exists. The per-panel `auSubtype` has been derived and tested
  since Phase D.
- **AAX** — gated by Avid: SDK under developer agreement + PACE/iLok signing, without which
  release Pro Tools won't load it. Off until users ask.
- **AUv3** — the AU story plus App Store distribution; a separate product decision.
- **VST2** — Steinberg closed licensing in 2018. Permanently out.

## Standing caveats

- ~~**First native build still unverified**: … CI cannot build the C++ side until the JUCE helper
  executables (excluded by `.gitignore`'s `*.exe`) are committed …~~ **Both halves resolved.** All
  three helpers are committed (`JUCE/bin/JUCE-8.0.7/`, guarded by
  `CE/web/test/vendoredJuceHelpers.test.js` against the ignore rule creeping back), and CI builds
  the C++ side on every run. The CLAP target configures and the wrapper attaches — verified on
  Linux 2026-08-23, where the build reaches the link and stops only on `dwmapi`.
  What is still unproven is a CLAP **host** loading one, which needs Windows and Bitwig or Reaper.
- **Python embed**: the CPython stdlib bundler only lays out the VST3 today. A `.clap` with
  embedded Python runs Python window-open only until a CLAP layout lands (the export script
  warns). Lua/JS are unaffected.
- **Native handlers** (C++/C#/Java modules): bundled next to the VST3 binary only, same story.
- The wrapper's known limitation (discrete/stepped parameters) does not apply: all exported
  panel parameters are continuous `AudioParameterFloat`s (`PanelParameters.h`).
