# Scripting and exporting from an installed copy

Choose the export route based on the panel's enabled scripts. The Windows
[packaging script](../tools/scripts/package-installer.ps1) stages Node, the
export scripts and four prebuilt players. Optional language tools are
provisioned separately. Installing a compiler alone does not add runtime
support to a template.

| Panel requirement | Export route |
| --- | --- |
| Lua or JavaScript | Use the installed player templates. |
| TypeScript | Export from the editor so it supplies compiled JavaScript. Raw TypeScript alone fails validation. |
| Embedded Python | Use a compiling VST3 export with the Python runtime. |
| C++ handler | Compile the handler and its native bridge. |
| C# handler | Provide the .NET SDK and native toolchain. |
| Java handler | Provide the JDK, including javac and jlink, and native toolchain. |

## Windows setup

Use the installer language choices or provision the corresponding tools using
[the toolchain manifest](../tools/toolchains/manifest.json). The Windows setup
uses llvm-mingw and Ninja for native bridges. The C# and Java choices include
those tools. A source build of the player itself needs the source checkout,
CMake, the web build and the platform compiler. Use an x64 Visual Studio
developer shell on Windows.

## How export chooses a player

[Template export](clap-export.md) copies a player and supplies the panel's
identity and data beside it. An earlier design assumed every new identity
required a fresh link. Reading identity at load removes that cost.

[Validation](../tools/scripts/exportValidation.mjs) rejects templates when the
panel requires embedded Python or compiled handlers. The compiling exporter
bundles these runtimes for VST3. Disable CLAP and LV2 for that build. Only
turn off a required runtime if you intend to ship without those scripts.

## Release check

Test on a machine without the build tools. Load the exported instrument,
close its editor and drive the handler from MIDI. Reopen the editor and
verify the resulting values. Check each language separately. Report a missing
SDK as untested. See [the end-to-end checklist](verify-end-to-end.md).
