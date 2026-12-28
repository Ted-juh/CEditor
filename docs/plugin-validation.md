# Validating exported plug-ins

`tools/scripts/validate-plugins.mjs` runs the hosts' own conformance suites over an export:
[pluginval](https://github.com/Tracktion/pluginval) (Tracktion) for `.vst3` and `.lv2`, and
[clap-validator](https://github.com/free-audio/clap-validator) (free-audio) for `.clap`.

```bash
node tools/scripts/validate-plugins.mjs                      # everything in export-out/
node tools/scripts/validate-plugins.mjs "export-out/My Panel.clap" --strictness 7
node tools/scripts/validate-plugins.mjs --report out/validation.json --require
```

Exit code 0 means every plug-in checked passed, 1 means one failed, 2 means nothing could be
checked. **A validator that is not installed is reported as "not run", never as a pass**, and
`--require` turns that into a failure, which is what a CI step should use.

To validate as part of an export, set `validatePlugins: true` in the panel's Export settings or
`CE_VALIDATE_EXPORT=1` in the environment of `export-panel-vst3.mjs`. It is opt-in because
pluginval takes a few minutes. A failure is printed; the export is not undone.

## Getting the validators

Neither is vendored: pluginval is GPLv3, and both are per-platform release binaries tens of MB in
size. They are separate programs that the script runs; nothing links against them.

| Validator | Where | Notes |
| --- | --- | --- |
| pluginval | [Releases](https://github.com/Tracktion/pluginval/releases) — `pluginval_Windows.zip`, `_macOS`, `_Linux` | One executable. |
| clap-validator | [free-audio/clap-validator](https://github.com/free-audio/clap-validator) | `cargo build --release`. 0.4.1 needs rustc 1.95 (`rustup toolchain install 1.95.0`, then `cargo +1.95.0 build --release`). |

The script looks for each one in this order: `$PLUGINVAL` / `$CLAP_VALIDATOR`, then
`tools/validators/<name>` (ignored by git — put them there), then `PATH`.

**GUI tests** open the plug-in's editor, which for a CONspire plug-in is a WebView. Off Windows and
macOS they are skipped automatically when there is no display; `--with-gui` or `--skip-gui` overrides
that.

Passing them off Windows says less than it seems. Until 2026-10-01 the player asked for WebView2 by
name on every platform, so on Linux its editor was a "WebView2 Runtime Unavailable" message, and the
GUI tests passed against that. The app had been fixed for the same thing (`docs/wine-compile.md`);
the player had not. A run now starts WebKitGTK's processes when the editor opens, but pluginval
closes each editor within seconds, long before a software-rendered page paints. A passing GUI test
on Linux therefore shows that the editor opens and closes cleanly, not that the panel draws.

## A panel with a Menu Bar

On 2026-12-06 a panel made for the purpose went through all three: a Menu Bar (titles, a submenu,
row shortcuts, a font), a knob its rows set, and a script that calls `ce.ui.menuRow` from
`onPanelReady`. pluginval passed the VST3 and the LV2 with the editor tests on, clap-validator
passed the CLAP (34 passed, 9 not applicable, the denormals warning the GAIA panel also gets). The
player log held no refused write and no script error. It did hold, twice, the notice a panel-view
member gives when a script calls it with the window closed, which is what `ce.ui.menuRow` is
meant to say there: a bar's rows are the panel view's, and a script that sets them in
`onPanelReady` sets them again each time the window opens.

## What it found the first time it ran

The first run was against the Roland GAIA panel exported as VST3, CLAP and LV2 on Linux. It
failed three ways out of three, and every one of these was a real defect in the product. None was a
quirk of the validator.

| Found by | Defect | Fixed in |
| --- | --- | --- |
| the build itself | No Linux plug-in could be linked: the scripting library and Lua were not position-independent. | `CMakeLists.txt` (`POSITION_INDEPENDENT_CODE`) |
| clap-validator `state-reproducibility-*` | After a project reload the host was never told to re-read parameter values. A DAW would keep showing defaults over a correctly restored state. | `PluginProcessor.h` `setStateInformation` |
| clap-validator `param-conversions` | Choice labels with any non-ASCII character (`Up · keep low+high`) converted from text to the first choice. | the CLAP-to-VST3 wrapper vendored at the time; the VST3 is now our own adapter, `CE/plugin-probe/src/vst3` |
| clap-validator `features-categories` | No main CLAP category, which CLAP requires. | `CMakeLists.txt` (`audio-effect`, matching the VST3's `Fx`) |
| pluginval, LV2 | A crash, and after a first fix a hang. Script engines were created and destroyed on the host's thread and used on the plug-in's message thread, so every JavaScript call failed with "stack overflow" (1.1 million lines in the player log), and teardown raced a timer. | `PluginProcessor.h` `onMessageThread` |

Two more came from reading the player log those runs left, not from a validator's verdict:

| Seen in | Defect | Fixed in |
| --- | --- | --- |
| 14,000 refused script writes | A plug-in built from a *saved* `.conspire` lacked every default-valued property, and the command-line exporter derived its host parameters from the sparse controls: 5 instead of 60 on QA-08. | `tools/scripts/lib/exportDocument.mjs`: a saved document is completed first. Build by hand with `prepare-export-panel.mjs`. |
| the MIDI flood guard, at every load | Every `set()` counted as a MIDI send, a label's text included, so painting a long list silently dropped the MIDI of the next bound control. | `BridgeScriptHost.h`: only writes to bound paths count. |

Two more when QA-08 was first run through clap-validator (October 2026), both in how a panel's
host parameters are built, and neither visible to pluginval:

| Found by | Defect | Fixed in |
| --- | --- | --- |
| clap-validator `state-reproducibility-*` | Two controls named `Cutoff` gave two host parameters one id, `Cutoff.value`. The host keys saved state by id, so a reload restored one and left the other at its default. | `exportParameters.js` `collectExportParameters` and `PanelParameters.h` `parseExportParameters`: the first entry with an id wins (the C++ for panels exported before) |
| clap-validator `param-conversions` | A float parameter with no step printed seven decimals, finer than a 32-bit value survives: read back from its own text, `0.5820895` printed `0.5820894`. | `PanelParameters.h` `buildParameterLayout`: five significant digits of the range's span |

One clap-validator **warning** remains and is understood:

- `process-audio-denormals` — processing takes several times longer on denormal input. The plug-in
  does not touch the audio at all, and adding flush-to-zero to `processBlock` did not change the
  figure, so the time is spent outside CONspire's code. It is also noise: the same GAIA build run
  six times gave 1.20×, 3.33×, 1.93×, a pass, 2.13× and a pass, timing a callback that does next to
  nothing.

The earlier `state-invalid-random` failure came from accepting random bytes
as valid state. Check that a malformed load reports failure and leaves the
previous state intact.

The VST3 passed pluginval at strictness 10 throughout. pluginval restores state into the same
instance, and clap-validator into a fresh one; only the fresh-instance case exposed the missing
re-read.

From 14 November 2026 every CLAP run on CI failed: 35 clap-validator tests, every one that creates
the plug-in, "Timed out after 45 seconds". The device-profile library had grown that day from 95
profiles to 363, some 400 MB of JSON, and every plug-in instance read all of it, though a panel
uses one or two: ten seconds an instance on a 32-thread machine, past 45 on CI's runner. The
exporter copied all of it beside every plug-in, too. A player's service now reads only the profiles
its panel names, two fallbacks and any other a role is mapped to (`DeviceProfileService`'s
panel-document constructor), and the exporter copies only those (`copyPanelProfiles` in
`tools/scripts/export-panel-template.mjs`). The same `descriptor-consistency` test went from 9.6 s
to 0.17 s, and the three formats validate in 41 s. pluginval's longer timeout had hidden it for the VST3 and the LV2.

## VST3 class IDs changed (beta break)

The VST3 is made by our own adapter since step 17 of the plan
([CE/plugin-probe/README.md](../CE/plugin-probe/README.md#the-vst3-adapter)). Its class ID is a
name-based UUID of the CLAP id, which is not the ID the library before it derived. To a host, an
export from before the change and the same panel exported now are different plug-ins, so an
existing project will not open the new export in place of the old one. Keep the old exported
binaries installed for existing projects, and use new exports for new ones. The validators do not
see this: each checks one build on its own.

## What it does not cover

- **Other platforms.** Repeat on each target OS. Record which validators ran
  and whether the editor painted. The historical Linux results above do not
  certify a Windows or macOS build.
- **The panel's own scripts.** The validators drive the plug-in with no hardware attached. A panel
  script that misbehaves only when a synth answers will not show up here.
