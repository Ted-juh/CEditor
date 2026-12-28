# Verify panel export end to end

Record the source commit, platform, panel GUID, host version and selected
formats. Use a copy of a panel and a separate output directory. Keep the
build log and record skipped checks.

## Source checkout

1. Follow [the native build instructions](../CLAUDE.md). Build the web page
   before the player. For a source export, use a fresh build directory for
   the baked panel. Never reuse the installer template build directory.
2. Export a panel with a continuous control and a menu. Check the host's
   parameter count, range and displayed labels. Run [the validators](plugin-validation.md).
3. Test script execution with the editor closed. For compiled handlers use
   [the native handler probe](../tools/scripts/nativeHandlers/probe-panel.mjs)
   and its `write`, `modules` and `check` steps. Run pluginval in process and keep
   the combined log. Each requested language must log its own marker.
4. Connect the intended synth or a MIDI monitor. Exercise input, output,
   preset recall and state restoration. Check that changing one instrument
   leaves a second instance alone.

## Installed Windows application

1. Follow the [Windows installer instructions](../tools/installer/README.md).
   Start with a clean Windows user away from the source checkout, without
   development tools or a system Node installation.
2. Launch the installed application from its shortcut. Open a panel that
   needs no optional runtimes. Export VST3, CLAP, LV2 and standalone. Move
   the [complete outputs](clap-export.md) to another directory.
3. Scan each plug-in with a compatible host. Check that the panel and its
   device profiles load. Open the standalone separately. Save a session,
   quit, reopen and compare the state.
4. Try a panel that requires a native handler. The template path should
   explain the missing runtime before replacing any existing export. Use
   the [compiling route](scripting-language-options-and-shippable-export.md)
   for the VST3 runtime test.

## Isolate a failure

If a plug-in fails to scan, check CPU architecture, the complete bundle and
cached identity first. If it scans but opens blank, check the browser runtime
and [profile directory](webview2-profiles.md). If the editor works but the
synth stays silent, trace the selected profile, port, channel and handler log.
A validator pass alone cannot prove a hardware response.
