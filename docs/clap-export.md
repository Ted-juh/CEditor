# Exporting a panel as CLAP

CONspire builds the player in [CE/plugin-probe](../CE/plugin-probe/CMakeLists.txt).
The CLAP target is `PanelProbe_clap`. The same project builds the VST3 (our own adapter over the same CLAP code),
the LV2 module and the standalone. HoSTage's ability to host Audio Units on
macOS is independent of the Windows installer’s four export formats.

## From the Windows installer

The installer builds `ConspireTemplate` once with `CONSPIRE_TEMPLATE_PLAYER=ON`.
[The exporter](../tools/scripts/export-panel-template.mjs) copies the selected
players, writes the panel and identity data, and includes the device profiles.
The player reads them at load through [Sidecar.cpp](../CE/plugin-probe/src/Sidecar.cpp).
Keep the panel GUID when updating an instrument that existing sessions use.

**VST3 class IDs changed in the beta.** The VST3 is now made by our own adapter
([CE/plugin-probe/README.md](../CE/plugin-probe/README.md#the-vst3-adapter)), which derives its
class ID from the CLAP id differently from the library it replaced. A panel exported before that
change and the same panel exported now are two different VST3 plug-ins to a host, GUID or not, and
a project saved with the old one will not load the new one in its place. Keep the old exported
VST3 installed for existing projects; use new exports in new projects. CLAP, LV2 and AU are not
affected.

| Format | What to move to the target machine |
| --- | --- |
| CLAP | The entire per-panel folder under the CLAP search path. The .clap file needs its neighbouring panel and profiles. |
| VST3 | The whole .vst3 bundle. Data lives in Contents/Resources. The exporter renames the inner module and removes stale template metadata. |
| LV2 | The whole .lv2 directory. [lv2.mjs](../tools/scripts/lib/lv2.mjs) generates fresh Turtle metadata for the panel. |
| Standalone | The application folder with all companion files. |

## When a build is needed

A source build can bake a panel into the player with `CE_VST_PANEL_PATH`.
Keep that build directory separate from the template build. Panels that require
compiled handlers or embedded Python need the [compiling exporter](scripting-language-options-and-shippable-export.md).

## Check the result

Export two panels with different GUIDs, install both away from the checkout,
rescan and open both in the same host. Check the names, parameters and MIDI.
Save a session, close the host and reload it. Re-export one panel with its
original GUID and repeat. A cached scan can hide a stale identity. Use a fresh
scan before diagnosing a collision. See [validator commands](plugin-validation.md).
