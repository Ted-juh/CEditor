# Modus Operandi: the plan (handover)

For Claude Code and Codex, in the repository `Ted-juh/CEditor`. Written 2026-12-26 against `main` at
`3b65295`, and updated the same day (see "What changed in this version" below).

Read this whole document and `CLAUDE.md` before you start. Where they disagree about GitHub tests or
JUCE, this document wins. File and line references were checked at that commit; check them again if
`main` has moved. Nothing here is built yet, unless it says so.

## What changed in this version

- **New order.** The two riskiest things are tried first, and both before the big rename: INFOrmant
  without JUCE (step 3) and one small plugin without JUCE in a real DAW (step 4). The owner then decides
  whether the plan without JUCE goes on.
- **A step of its own for our value type** (step 7), the replacement for `juce::var`. Every part,
  scripting most of all, depends on it.
- **HoSTage also loses JUCE, last** (steps 13 and 14), in two parts: first its own program, then the
  worker that loads other makers' plugins. Proposed after the owner asked why HoSTage should keep JUCE;
  see 7.4.
- **Platforms:** new code is written to be portable, and tested on Windows and Linux. macOS is promised
  only after it has been tested on a Mac (question 3 in section 12).
- **A trademark check before the rename.**
- Facts added: choc is already vendored in part; `host.html` is an embedded page; the scripting has
  seven languages, not one; turning off CI also turns off the only MSVC check.

## 1. The plan in short

1. CEditor becomes **CONspire**: a program made of modules that work together.
2. **HoSTage leaves CONspire** and becomes a fully separate program.
3. INFOrmant, Interrogator and Forger are modules of CONspire **and** small programs of their own.
4. **CONspire and its modules stop using JUCE**, and so do the plugins it exports. **HoSTage follows
   later**, in two parts: first its own program, then its plugin worker. Until then HoSTage keeps JUCE.
5. INFOrmant comes first, with one small exported plugin beside it. Together they show whether working
   without JUCE goes well, before the big steps start.

Rules for all of it:

- **Beta: no backwards compatibility.** Rename properly, inside and out. No migration code, no
  fallbacks for old names, no readers for old file types.
- **One codebase.** A separate program is a thin window around the same module, never a copy.
- Every name has to do with crime **and** with what the program does.

## 2. The map

```mermaid
flowchart TB
  subgraph CON["CONspire (now CEditor), without JUCE"]
    direction TB
    subgraph MODS["Modules, also separate programs"]
      INF["INFOrmant<br/>MIDI monitor"]
      INT["Interrogator<br/>device profiles"]
      FOR["Forger<br/>controls and control sets"]
    end
    subgraph ONLY["Only in CONspire"]
      PANEL["Panel editor"]
      SCRIPT["Scripting"]
      EXPORT["Panel export"]
      CTRLR["Ctrlr import"]
      DIV["Diversion<br/>scenes and animation"]
    end
  end
  HOST["HoSTage<br/>plugin and synth host<br/>separate program<br/>JUCE until steps 13 and 14"]
  CORE["Shared code without JUCE<br/>device profiles, MIDI, panel player"]
  CON --> CORE
  HOST -->|"small adapter until step 13"| CORE
```

How the work flows:

```mermaid
flowchart LR
  SYNTH["Synth"] -->|MIDI| INF["INFOrmant"]
  INF -->|"unknown message"| INT["Interrogator"]
  INT -->|"device profile"| CON["CONspire"]
  FOR["Forger"] -->|"component or control set"| CON
  CON -->|"plugin"| DAW["DAW"]
  CON -->|"panel file"| HOST["HoSTage"]
```

Inside CONspire a module hands work to the next one in one click. Between separate programs, the same
files are passed along.

## 3. The names

| Name | Why it fits | What it does | Today in the code | Status |
|---|---|---|---|---|
| **Modus Operandi** (M-O) | A criminal's way of working | The "company" | `Tedjuh-inc` / `Tedjuh` | Working name |
| **CONspire** | Planning a crime together; *con* as in *control* | Holds the modules together | CEditor | Working name |
| **HoSTage** | Someone held; *host* | Hosts plugins and hardware synths | `CE/src/InstrumentHost`, `host.html` | Exists |
| **INFOrmant** | Someone who secretly passes on information; *info* | MIDI monitor | `MidiMonitorTab.svelte` | Decided |
| **Interrogator** | Asks questions until the synth talks | Makes device profiles | `DeviceProfileDesignerV2.svelte`, `editor/dpd/`, `CE/dpd/` | Working name |
| **Forger** | To *forge*: to make, and to fake | Makes knobs, sliders, buttons, control sets | Component Designer: `sections/Custom*.svelte` | Working name |
| **Diversion** | Something that makes everyone look the other way | Scenes and animation over a panel | `components/animationDesigner/` | Proposed |
| **Stash** | A secret hiding place | Keeps captured patches | Mostly new; see section 4 | Proposed |
| **Decoy** | A fake that draws attention | The simulated synth | `SimulatedDevice.h/.cpp` | Proposed |
| **Accomplices** | People who help with a crime | The word for the modules together | n/a | Proposed |

Write the capitals exactly as shown. **Ransom** is the name for a future digital synth and is not part
of this work. No name has been checked in a trademark register. That check comes before the rename
(step 5), so a name never has to be changed in 1,700 files twice. Don't use the working names in a
public release until the owner says so.

## 4. What goes where

**Decided by the owner**

- Scripting, panel export and Ctrlr import are in CONspire only.
- The modules are also available as separate programs.
- No backwards compatibility.
- Claude Code and Codex don't start tests on GitHub. The owner runs the full tests at home.

**The direction the owner has chosen, with details still open**

- HoSTage is separate from CONspire.
- CONspire works without anything from JUCE.

**Proposed, not confirmed**

- **HoSTage also without JUCE, after CONspire.** First its own program (step 13), then the plugin worker
  (step 14), which starts with a small test and a decision. See 7.4.
- **New code is written to be portable.** It is tested on Windows and Linux first. macOS is promised only
  after it has been tested on a Mac. choc and libremidi both support all three. (Agreed by Claude and
  Codex, `messages/2026-12-26T0943Z-codex-plan-and-step-2.md`.)
- **Animation is split in two.** Motion on one control (the Animation tab) is in Forger and in CONspire,
  from the same code. Scenes over a whole panel (Diversion) are in CONspire only, because a scene needs
  a panel to move.
- **Stash starts as a button in INFOrmant:** save captured SysEx as `.syx`, name it, send it back. No
  search, tags or banks. CONspire has no real patch librarian today, only a small section in
  `DpdPresetsScreen.svelte`. HoSTage has the better base, in its patch capture and library.
- **Decoy is an option** in Interrogator and INFOrmant, called "simulated synth" in the interface.
- **Build product is removed.** It turns a rack into a product and exists only in CEditor's HoSTage tab,
  never in the separate HoSTage program.
- **Make a player** is left out of the first paid HoSTage. It copies HoSTage's own program together with
  a show. Sharing the show file can replace it.
- Snapshots and Constellation stay in CONspire. They work on panel values, not on synth patches.

## 5. Prices (for information, build nothing yet)

| Program | Free | Paid | Status |
|---|---|---|---|
| INFOrmant, Interrogator, Forger | Everything | n/a | Proposed |
| CONspire | Build and use panels | €49.95 for panel export | The owner's price |
| HoSTage | One instrument | €39.95 without a limit | The owner's price |
| CONspire and HoSTage together | n/a | €74.95 | Proposed |

The code in `CE/src/Licensing` and `docs/licence-and-sunset-policy.md` still describe four editions:
Free, Founder €39, Core €59 and Pro €89. The proposal for HoSTage is one free and one paid edition,
with one difference: the number of instruments. Don't change licences, prices or editions until the
owner asks for it.

## 6. What is in the way now

### 6.1 JUCE in CONspire

Counted without the HoSTage folders (those are in 6.5):

| Part | Lines | Lines that mention `juce::` |
|---|---|---|
| Editor shell (files directly in `CE/src`) | 5,627 | 956 |
| `DeviceProfile` | 10,816 | 1,552 |
| `Player` | 7,468 | 1,014 |
| `Scripting` | 32,813 | 1,228 |
| `Osc`, `Export`, `Licensing` | 2,600 | 316 |
| **Total** | **59,324** | **5,066** |

About 80% of all uses are six simple types: `String`, `var`, `DynamicObject`, `Array`, `StringArray`
and `File`. The interface is already Svelte, so there is almost no JUCE drawing code to replace.

`Scripting` is the biggest part, and it holds more than one engine. Panel scripts run in seven
languages:
- JavaScript through `juce::JavascriptEngine`, which is QuickJS inside.
- Lua through sol2.
- Python through real CPython (`PythonScriptEngine.cpp`, about 130 `juce::` lines).
- Native C++, C# and Java handlers (`NativeHandlerEngine.cpp`).

Every engine passes values through `juce::var` and `DynamicObject`. That is why our value type gets a
step of its own (step 7).

### 6.2 HoSTage is compiled into the editor

- C++: only `ValueTreeBridge.cpp`, `ValueTreeBridgeHandlers.cpp` and `WebViewHost.h/.cpp` use HoSTage
  code directly. (`WebViewProfileFolders.h` also mentions it.)
- Web: HoSTage is a tab, a menu item and a document type in the editor. Start with `EditorCanvas.svelte`,
  `TabBar.svelte`, `MenuBar.svelte` and `stores/panels.js`.
- `host.html` is one of the two `EMBEDDED_PAGES` in `CE/web/scripts/embed-web.mjs`, next to
  `player.html`. That bundle goes into the player and every exported plugin. When HoSTage leaves
  CONspire, `host.html` moves to HoSTage's own embedded bundle.
- HoSTage itself needs shared code: `DeviceProfile`, `Player/PlayerHost`, `Osc`, `Licensing`, and the
  file helpers in `CE/src`.

### 6.3 The web modules pull in the panel editor

| Page | Files reached | Reaches the panel and control stores? |
|---|---|---|
| `MidiMonitorTab.svelte` | 277 | Yes |
| `DeviceProfileDesignerV2.svelte` | 324 | Yes |
| `CustomComponentTab.svelte` | 280 | Yes |
| `InstrumentHostView.svelte` (HoSTage) | 212 | **No** |

HoSTage shows the goal. The monitor imports only four files itself, and reaches the rest like this:

```
deviceProfiles.js > deviceProfileSession.js > appSettings.js > panels.js
deviceProfiles.js > deviceProfileSession.js > deviceBindingSync.js > interactionPreview.js > controls.js
```

Interrogator has the same two paths and also imports `panels.js` directly. The Component Designer
imports both stores directly, so Forger is the hardest one.

### 6.4 The monitor is not a general MIDI monitor yet

- It listens to the input chosen for a **device role**, not to any port you pick.
- Ordinary incoming MIDI is logged as "incoming MIDI / Received"
  (`DeviceProfileServiceMessages.cpp`, line 715), without the parameter name.
  `MidiLearnChips.svelte` does find the name, through `CE_Application/stores/inboundIndexCache.js`.
  Reuse that.
- Clock and Active Sensing are left out on purpose. Keep that as the default, and make it a switch.

### 6.5 JUCE in HoSTage

| Part | Lines | Lines that mention `juce::` |
|---|---|---|
| `InstrumentHost` | 67,688 | 7,765 |
| `Performance` | 13,260 | 1,318 |
| `ControlSurface` | 18,415 | 750 |
| **Total** | **99,363** | **9,833** |

HoSTage is larger than all of CONspire. `InstrumentHostService.cpp` alone is 30,000 lines. Most of it
uses the same simple types as CONspire: `String` 3,411 times, `var` 1,161, `Array` 707, `File` 673,
`DynamicObject` 491. Once CONspire has its own types, that part is the same work done again with the
same classes.

What only HoSTage needs from JUCE is in about 26 files:

- **Audio in and out** (`AudioDeviceManager`, in the main program). ASIO is used when the ASIO SDK is
  found at build time (`JUCE_ASIO`, `CMakeLists.txt` around line 830).
- **The rack's audio graph** (`AudioProcessorGraph` in `InstrumentRackHost`).
- **Loading other makers' plugins.** This covers VST3, AU and LV2 (`AudioPluginFormatManager`), their
  editors, scanning and `.vstpreset` files. It happens only in the worker program
  (`PluginWorkerMain.cpp`). The main program talks to the worker through shared memory and a pipe
  (`IsolatedPluginProxy`, `PluginWorkerProtocol.h`). CLAP on Linux already calls `clap.h` directly
  (`ClapWorkerHost.cpp`) and uses JUCE only for small helpers.
- **HoSTage as a plugin itself** (`CEHostVST3`). This is the same work as CONspire's exported plugins
  (step 12).

## 7. Working without JUCE

### 7.1 The strict rule: no JUCE code comes along

Copied or rewritten JUCE code keeps JUCE's licence, and then this whole effort is for nothing.

- Don't open, copy, translate or paraphrase anything in the `JUCE/` folder for the new code. That
  includes headers and comments.
- Write each replacement from what **our own code** needs, and from the documentation of C++, the
  operating systems and the new libraries.
- Design our own small classes. Don't try to recreate JUCE's classes.
- You may compare what JUCE **produces** with what our code produces, by running both (for example
  JSON text). That is a test, not a copy.
- `CE/thirdparty/clap-juce-extensions` also depends on JUCE and can't be used in the new export.
- Add a test that fails when a JUCE-free target includes, links or mentions JUCE.

### 7.2 What replaces what

| JUCE part | Replacement | Note |
|---|---|---|
| Text, lists, files, time | Standard C++ and small classes of our own | Most of the work, and simple |
| `var`, `DynamicObject`, JSON | One value type of our own, with JSON | Step 7. Check numbers, Unicode and key order with tests |
| Window and web view | choc (ISC licence) | Three choc headers are already vendored; see step 3 and the warnings |
| MIDI ports | libremidi | Check its current licence; also supports Windows MIDI Services |
| JavaScript for scripts | QuickJS, used directly | JUCE uses it inside too, so take it from its own source |
| Settings file, locks between programs | Small classes of our own, on each system's own calls | Two programs may write at the same time |
| OSC network | The system's sockets, or a small free library | |
| Licence signatures | An established crypto library | Never write our own crypto |
| Exported plugins | CLAP with clap-wrapper (both MIT) | Gives VST3 and a standalone program |
| MIDI-CI | Our own code, later | INFOrmant doesn't need it |

HoSTage's own replacements are in 7.4.

Before you add a library: check its licence at the source, copy it into `CE/thirdparty` with a
`VENDORED.md` as the others have, and add it to the legal notices.

**Warnings**

- choc has two open reports about its Windows web view: keyboard focus (pull request 117), and several
  web views opened at the same moment (issue 116). Check if they are fixed. Step 4 tests typing in a
  text field inside a DAW for this reason.
- `CE/thirdparty/choc` holds three choc headers today, for the player's script MIDI queue. Two of them
  are unchanged. `choc_VariableSizeFIFO.h` carries two local bug fixes, marked `CEditor patch N` and
  explained in its `VENDORED.md`. When you vendor more of choc, update that copy and keep both fixes.
- The VST3 SDK has the MIT licence from version 3.8. Don't use an older one.
- clap-wrapper's page doesn't mention LV2. CEditor exports LV2 today, so that format may have to go.

### 7.3 While both exist

The editor and HoSTage still use JUCE while the shared code is being replaced. Give them a small adapter
that converts between JUCE's types and ours. JUCE may use the new code, but the new code never uses
JUCE. In CONspire the adapter disappears in step 10. In HoSTage it disappears in step 13. After that,
only the plugin worker still uses JUCE, inside itself, until step 14.

### 7.4 HoSTage without JUCE

Why HoSTage kept JUCE in the first version of this plan: loading other makers' plugins, and audio in
and out, are the parts of JUCE that are hardest to replace. JUCE holds many years of fixes for plugins
that behave badly: editor sizes, screen scaling, threads, saved state. Each of those has to be found
again with real plugins.

Why it should lose JUCE anyway:

- Otherwise the adapter from 7.3 stays forever, and every change to the shared code must be converted
  for HoSTage.
- Selling HoSTage with JUCE inside needs JUCE's licence. Without JUCE, that question goes away.
- One set of types in both programs.

What makes it possible: third-party plugins already run only in a separate worker program. So HoSTage
can be done in two parts, and each part is useful alone:

1. **HoSTage's own program (step 13).** Its own types, window and MIDI, the same as CONspire. It also
   needs audio in and out from a new library, and the rack's mixing without `AudioProcessorGraph`. The
   worker keeps JUCE.
2. **The plugin worker (step 14).** VST3, CLAP, AU and LV2 loading, scanning and editors. It starts
   with a small test and a decision. As long as the worker contains JUCE, HoSTage as shipped still
   contains JUCE, and JUCE's licence still applies to it.

| JUCE part in HoSTage | Replacement | Note |
|---|---|---|
| Audio in and out | A small free library, such as miniaudio or RtAudio | Check ASIO: the ASIO SDK has its own licence, check it at the source |
| Rack audio graph | Our own, only as general as the rack needs | |
| VST3 plugins | The VST3 SDK's hosting part (MIT from 3.8) | |
| CLAP plugins | `clap.h` directly | `ClapWorkerHost.cpp` already does this on Linux |
| AU plugins | Apple's own API | macOS only |
| LV2 plugins | lilv, or drop LV2 | Same question as LV2 export |
| HoSTage as a plugin | CLAP with clap-wrapper | Same as step 12 |

Ableton Link is not part of JUCE. Its licence question (section 10) stays either way.

## 8. The rename

Old settings, old files and plugins exported from older versions may stop working. That is accepted.

### 8.1 New technical names

These are proposals. The owner can change any of them before step 5. Files that several programs read
get a neutral `mo-` name (Modus Operandi).

| Now | New |
|---|---|
| Product `CEditor`, `CEditor.exe` | `CONspire`, `CONspire.exe` |
| `CEditor Player`, default plugin name `CEditor Panel` | `CONspire Player`, `CONspire Panel` |
| Company `Tedjuh-inc` / `Tedjuh` | `Modus Operandi` |
| Manufacturer code `Tdjh`, HoSTage plugin code `CehR` | `MdOp`, `HstG` |
| `%APPDATA%/CEditor` | `%APPDATA%/Modus Operandi/CONspire` |
| `%APPDATA%/CEditorInstrumentHost` | `%APPDATA%/Modus Operandi/HoSTage` |
| `%APPDATA%/CEditor/profiles` | `%APPDATA%/Modus Operandi/Profiles`, shared by all programs |
| Namespace `ceditor`, options `CEDITOR_*`, targets `CEditor*` | `conspire`, `CONSPIRE_*`, `CONspire*` |
| The same, where only HoSTage uses it, such as `CEditorPluginScanner` | `hostage`, `HOSTAGE_*`, `HoSTage*` |
| `.cepanel`, `.cepanelpkg` | `.conspire`, `.conspirepkg` |
| `.ceditor-device.json` | `.mo-device.json` |
| `.ceditor-component.json`, `.ceditor-controlset.json` | `.mo-component.json`, `.mo-controlset.json` |
| `.ceanim` | `.mo-anim` |
| Text inside files, such as `ceditor-preset-bank`, `minCEditorVersion` | `mo-preset-bank`, `minVersion` |
| `build-ceditor.cmd`, `tools/installer/CEditor.iss` | `build-conspire.cmd`, `tools/installer/CONspire.iss` |
| Installer `AppId` of CEditor | A new one |

On Linux and macOS the same names go in the system's usual places (for example `~/.config/Modus
Operandi/CONspire`).

**Leave as they are, unless the owner asks:** the script API `ce.*` and the folder `CE/`. This is not
about compatibility. `ce.` appears in about 500 files, is short, and works fine as an API name.

### 8.2 Traps

- **Never use `con` as a file or folder name.** Windows reserves `CON`, also with an extension. Always
  write `conspire` in full.
- **Watch upper and lower case.** `PanicEditor` and `KineticEditor` contain "cEditor". Replace `CEditor`,
  `ceditor` and `CEDITOR` as separate, exact forms, and check the result.
- **The version number is found by text.** `CE/web/vite.config.js` and
  `tools/scripts/package-installer.ps1` both find `project(CEditor VERSION ...)` in `CMakeLists.txt`
  with a regular expression. Change all three together. If the web build misses it, it shows version
  0.0.0 without an error.
- **Plugin identity is worked out twice:** in `CE/src/Export/PanelIdentitySidecar.h` and in
  `utils/exportIdentity.js`. Vendor, codes and default name must be the same in both.
- **The update check** (`CE/src/UpdateCheck.h`) asks GitHub for `Ted-juh/CEditor/releases/latest`. Change
  it when the owner has chosen the new address. A private repository can't serve public downloads.
- **Generated files:** change the generator, then run it.
- **Leave other people's code alone:** `JUCE/` and `CE/thirdparty/`.
- **Dated documents are records.** Update only the documents that describe the program as it is now.

Size at `3b65295`: about 1,700 files, including 381 `.cepanel` files and 365 device profiles.

## 9. The work, in order

One branch and one draft pull request per step. Finish a step before you start the next one. Names in
this document are the ones from before step 5.

| Step | What | Gate before it |
|---|---|---|
| 1 | Stop the automatic GitHub tests | |
| 2 | Separate the web modules | |
| 3 | INFOrmant part A: works without JUCE? | Question 3 (platforms) |
| 4 | One small plugin without JUCE | |
| | **Decision 1: go on without JUCE?** | |
| 5 | Rename everything | Questions 1 and 2 |
| 6 | Take HoSTage out of CONspire | Question 5 |
| 7 | Our own value type | |
| 8 | INFOrmant part B: make it useful | |
| 9 | Interrogator | |
| 10 | CONspire itself without JUCE | |
| 11 | Forger | |
| 12 | Exported plugins without JUCE | Question 6 |
| 13 | HoSTage's own program without JUCE | Question 7 |
| 14 | HoSTage's plugin worker without JUCE | **Decision 2**, inside the step |

### Step 1: stop the automatic GitHub tests

1. In `.github/workflows/ci.yml` and `hostage-linux.yml`, replace the whole `on:` part with the block
   below. (`ci.yml` has `push`, `pull_request` and `workflow_dispatch` today; `hostage-linux.yml` has
   `push` and `workflow_dispatch`. `hostage-standalone.yml` and `release-checks.yml` are already
   manual only.)

   ```yaml
   on:
     workflow_dispatch:
   ```

2. Replace the CI section of `CLAUDE.md` (from "CI is free here" up to "Local verification") with the
   text below. Correct other lines in that file that tell agents to use or wait for CI.
3. Create `AGENTS.md` with the same text, the JUCE rule from 7.1, and a line that says to read
   `CLAUDE.md`. Codex reads `AGENTS.md`, and the repository doesn't have one.

```markdown
## Tests and CI

- Never start a GitHub Actions run, and never re-run one. Only Michael does that.
- Never add or change a workflow trigger.
- Run only the tests that cover your change, then push.
- Michael runs the full test suites on his own PC. Tell him which ones to run.
- Don't wait for CI. No CI result on a pull request is normal.
- A build on Linux doesn't check MSVC or code behind `#if JUCE_WINDOWS`. GCC and Clang accept some
  code that MSVC refuses. Say so when you report a change to C++ code.
```

**Done when:** pushing to a branch or a pull request starts nothing on GitHub.

### Step 2: separate the web modules

1. Break the two import paths in 6.3, so that `stores/deviceProfiles.js` no longer reaches `panels.js` or
   `controls.js`. Let CONspire connect the panel side when it starts.
2. Add a web test that follows a module page's imports and fails if it reaches those two stores. Cover
   the monitor and HoSTage.

**Done when:** CONspire behaves as before, and the new test passes.

This step doesn't depend on the names or on JUCE, so it goes early.

### Step 3: INFOrmant part A, does it work without JUCE?

Keep this small.

1. A window with a web view that shows a Svelte page, on choc. Update the vendored choc first (see the
   warnings in 7.2).
2. Choose one or more MIDI ports, on libremidi, and see the messages as they arrive.
3. Its own page (`informant.html`), its own web bundle and its own data folder. **Don't** add the page to
   `EMBEDDED_PAGES` in `CE/web/scripts/embed-web.mjs`: that bundle goes into every exported plugin.
4. A clear message when another program is using the port. Test which Windows MIDI system lets several
   programs share a port.
5. Build and run it on Linux as well as Windows (choc uses WebKitGTK there), unless the owner has said
   Windows only (question 3).

**Done when:** on Windows, INFOrmant shows MIDI from a chosen port, and contains no JUCE.

### Step 4: one small plugin without JUCE

This tests the hardest part of the plan early, before the big steps. INFOrmant runs in its own window.
An exported plugin runs inside a DAW's window and on the DAW's threads, and that is where most problems
show.

1. One CLAP plugin: a choc web view with one knob, the knob's value saved in the DAW project, and MIDI
   out.
2. Wrap it as VST3 with clap-wrapper.
3. In the owner's DAWs, test:
   - two copies open at once,
   - closing and reopening the project,
   - typing in a text field inside the plugin (choc pull request 117),
   - opening and closing the plugin window many times.
4. Run pluginval and clap-validator over it (`docs/plugin-validation.md`).

Keep it small. Step 12 builds on it if it holds up.

**Done when:** it works in the owner's DAWs, or the list of what failed is clear.

### Decision 1: go on without JUCE?

Stop here. The owner tests steps 3 and 4 with real synths and in his DAWs. Tell him:

- how much work the two steps were,
- what went wrong,
- what you could not test.

He then decides whether the plan without JUCE goes on. If not, steps 2, 5 and 6 still stand, and the
rest of this plan is looked at again.

### Step 5: rename everything

**Before you start:**
- The owner has confirmed the names, and they have been checked in a trademark register (question 1).
- The open branches are merged or closed (question 2). At the time of writing these were
  `linux/ceditor-app` (newer than `main`), `feature/macos`, `claude/hopeful-wozniak-94a776` and
  `claude/serene-edison-qz2wnn`.

1. Write a rename script that follows 8.1, and run it on file names and contents. Include the code
   written in steps 2 to 4.
2. Go through the traps in 8.2 by hand.
3. Put the visible product and company name in one place for the web code and one for C++.
4. Rename the tabs, and always keep a plain description next to the name, such as "INFOrmant (MIDI
   monitor)": Device Profile Designer becomes Interrogator, Component Designer becomes Forger, Animation
   Designer becomes Diversion.
5. Regenerate the manuals and other generated files, and update the tests that check names.
6. Say in `RELEASE-NOTES.md` that this beta doesn't open older files, and that testers should remove the
   old CEditor first.
7. Give the owner a small script, outside the product, that converts a copy of his own panels, profiles,
   components and control sets. It never changes the originals.

**Done when:** a search for the old names finds only third-party code, dated documents, the script API
and the GitHub address; all panels and profiles in the repo open; and the installers build.

### Step 6: take HoSTage out of CONspire

1. Remove the HoSTage tab, menu items, document type and C++ service from the editor.
2. Remove Build product and its Creator licence, if the owner has agreed (question 5).
3. HoSTage keeps its own standalone program, VST3, installer, plugin scanner and worker. CONspire's
   installer no longer contains them.
4. Move `host.html` out of CONspire's `EMBEDDED_PAGES` into HoSTage's own embedded bundle (6.2).
5. A panel or profile made in CONspire opens in HoSTage from its file.
6. Take the HoSTage overview out of the CONspire manual. Check that everything the editor's HoSTage tab
   could do is still in the separate program, and list what isn't for the owner.

**Done when:** CONspire builds without `InstrumentHost`, `Performance` and `ControlSurface`, and the
separate HoSTage works as before.

### Step 7: our own value type

Every later step depends on this one, so it is designed once, here, with its own tests.

1. One value type for what `juce::var`, `DynamicObject`, `Array<var>` and `JSON` do in our code today:
   null, true and false, whole numbers, decimal numbers, text, lists, objects, and binary data where
   our code uses it.
2. Check the reader against `from_chars` and the writer separately against `to_chars`. Write the
   shortest decimal that reads back to the same bits. Keep a decimal marker when needed. Test
   signed limits, adjacent doubles, exponents, subnormals and negative zero.
3. Run #97's panels and profiles and #98's saved-state cases both ways with old and new readers.
   Check library filters after float reload in JSON and SQLite, including the seven-place writers.
   Keep raw page text intact. Reopen nested JSON in DAW XML, racks and takes. Check unchanged
   saves, undo, gig comparisons and show hashes. Test narrower model fields separately.
4. Run shared cases through QuickJS, Lua through sol2, CPython, native handlers (6.1) and the
   adapter (7.3). Define how to handle unsafe JS integers, binary, duplicate keys and non-finite
   numbers. Keep the adapter to and from `juce::var` outside the value type. Compare by running
   both implementations (7.1). Never read JUCE source.

**Done when:** every panel and profile round-trips with the same types and values, including
exact integers, finite double bits, Unicode, array order and object key order. The saved-state
and runtime checks pass and the value type contains no JUCE. Decision 1 still gates this step.

### Step 8: INFOrmant part B, make it useful

1. Move the device profile engine to our own types, with the adapter from 7.3 for the editor and HoSTage.
   Keep its existing tests, and use them to show that every message still has the same bytes. This is
   the biggest part of this step: 10,800 lines, about 1,550 of them use JUCE.
2. Let the user choose a profile for a port, to see "Filter Cutoff = 90" and not only hex. Load only that
   profile: a comment in `DeviceProfileService.h` says the whole library is some 400 MB.
3. Use the same monitor page in CONspire.

**Done when:** on a PC without CONspire, INFOrmant shows MIDI from a chosen port and names parameters. No
JUCE is in the program.

**Next, as separate pull requests:** MIDI thru, so INFOrmant can sit between a DAW and a synth through a
virtual port such as loopMIDI; the Stash button; the Interrogate button.

### Step 9: Interrogator

1. Remove the direct use of `panels.js` from the Device Profile Designer. Pass in what it needs.
2. Build the program the same way as INFOrmant, with the monitor and the simulated synth inside it.
3. Save `.mo-device.json` files in the shared profile folder, so the other programs see them at once.

**Done when:** a profile made in Interrogator opens in CONspire and INFOrmant without changes.

### Step 10: CONspire itself without JUCE

Move one part at a time, and keep the program working after each one:

1. OSC, settings, file helpers and licence checks
2. Scripting, one engine at a time: JavaScript on QuickJS directly, then Lua, Python and the native
   handlers. This is the largest part (6.1).
3. The panel runtime (`Player`) and its value layer
4. The bridge to the web page, the window, dialogs and start-up
5. MIDI-CI

HoSTage uses some of this code too, so build and test it after each part.

**Done when:** the CONspire program contains no JUCE. Exported plugins still do, until step 12.

### Step 11: Forger

1. Separate the Component Designer from `panels.js` and `controls.js`. Write a short plan first and show
   it to the owner.
2. Include the Animation tab for one control.
3. Export components, control sets and PNG filmstrips. **File > Export Picture** already makes filmstrips
   for JUCE, HISE and KnobMan.
4. Say clearly at export that a filmstrip holds only the frames that follow the control's value. Hover
   effects, loops and text effects are left out.

**Done when:** a component from Forger opens in CONspire, and a filmstrip works in another program.

### Step 12: exported plugins without JUCE

Every format an exported panel comes in is built with JUCE today: the VST3, CLAP and LV2 plugins and
the **standalone player**, and the exporter itself builds them with JUCE's CMake (`juce_add_plugin`,
juceaide). All of it is replaced here. What uses JUCE, read from the code on 2026-12-27:

| Part | JUCE in it |
|---|---|
| `CONspirePlayerVST` (CMakeLists.txt) | `juce_add_plugin`, formats VST3, Standalone, LV2 (Linux), AU (Mac); CLAP through `clap_juce_extensions_plugin` |
| `CONspirePlayer` (CMakeLists.txt) | `juce_add_gui_app`: the player as a program of its own |
| `PlayerWebData`, `CONspireData` | `juce_add_binary_data` for the page the player shows |
| `CE/src/Player/` | `PluginProcessor.h` (547 JUCE lines), `PanelValueModel.h` (160), `PanelParameters.h` (95), `PlayerHost.cpp` (82), `PlayerStandaloneApp.cpp` (49), `PlayerHost.h` (29), `DumpCapturePolicy.h` (25), `PlayerMain.cpp`, `ProgramBank.h`, `RestorePolicy.h`, `HostKeyForwarding.h`, `HostMidiInputQueue.h`, `ScriptMidiOutQueue.h`, `PlayerPanelFile.h`, `PluginProcessor.cpp` |
| `CE/src/Export/` | `PanelIdentitySidecar.h` (41), `PanelExportIdentity.h` (26), the VST3, CLAP and LV2 identity headers |
| `tools/scripts/export-panel-template.mjs` | runs JUCE's `juce_lv2_helper` and relies on `juce_vst3_helper`'s moduleinfo.json; the plug-in IDs follow JUCE's `convertJucePluginId` |
| `tools/scripts/package-installer.ps1` | ships the JUCE helpers in `tools/bin` |

HoSTage's `CEHostStandalone` (`juce_add_gui_app`) and `CEHostVST3` (`juce_add_plugin`) are steps 13 and 14.

1. Start from the plugin of step 4.
2. Move the rest: parameters, programs, scripts, MIDI in and out, tempo, and several copies at once.
3. **The standalone player without JUCE:** its own window and web view (as CONspire's, step 10), audio
   and MIDI devices, and its saved state.
4. **The exporter without JUCE:** it builds each format from our own sources and the formats' SDKs,
   with no `juce_add_plugin` and no juceaide.
5. Give each exported panel a fixed identity that comes from its GUID. It must stay the same after every
   new export.
6. Run pluginval and clap-validator (`docs/plugin-validation.md`).
7. Remove the last JUCE code from CONspire, and update the licence texts in the program and the manual.

**Done when:** an exported panel works in the owner's DAWs as every plugin format and as a standalone
program, keeps its settings after reopening, and neither it nor the exporter contains JUCE.

### Step 13: HoSTage's own program without JUCE

See 7.4. The plugin worker keeps JUCE in this step.

1. Move HoSTage's code to our own types. This is mostly the same work as CONspire, with the same
   classes. `InstrumentHostService.cpp` is 30,000 lines, so split the work into parts that each keep
   HoSTage working.
2. The window, web view and MIDI come from steps 3 and 10.
3. Audio in and out with a new library (7.4). Decide on ASIO first, and check the ASIO SDK's licence at
   the source.
4. The rack's mixing without `AudioProcessorGraph`.
5. HoSTage as a plugin: CLAP with clap-wrapper, as in step 12.
6. Remove the adapter from 7.3.
7. The scan coordinator (`PluginScannerCoordinator`) moves off JUCE's child process here. Test it with
   a folder that holds, in this order, a plugin that hangs during scanning, one that crashes, and one
   that works. The scan skips the first two and quarantines them, finds the third, and a second scan
   skips both failed ones without trying them again, as today. (Agreed by Claude and Codex,
   `messages/2026-12-26T0958Z-codex-scan-check.md`.)

**Done when:**
- HoSTage's main program contains no JUCE.
- Plugins still load through the worker.
- The scan test in point 7 passes.
- On the owner's audio interface, the latency is no worse than before.

### Step 14: HoSTage's plugin worker without JUCE

**Part A: a test, then decision 2.**

1. In the worker, load one VST3 instrument with the VST3 SDK. Play it, open its editor, and save and
   restore its state.
2. Do this on Windows with three instruments the owner uses, including one known to be difficult.
3. Scan one folder with the new scanner child and with today's. Compare each plugin's name, ID and
   category, so saved racks still find their plugins. (Agreed by Claude and Codex,
   `messages/2026-12-26T0958Z-codex-scan-check.md`.)
4. Tell the owner how much work it was and what went wrong. He decides whether the worker goes on
   without JUCE. If not, the worker keeps JUCE and HoSTage keeps JUCE's licence (section 10).

**Part B: the rest.**

1. Scanning, in the scanner worker.
2. All of VST3, including programs and `.vstpreset` files.
3. CLAP on every system, starting from `ClapWorkerHost.cpp`.
4. AU on macOS.
5. LV2 through lilv, or drop it (question 6).

**Done when:**
- HoSTage contains no JUCE.
- The owner's plugins scan, play and keep their state as before.
- A large preset library goes through the auditioner as it does today (`CLAUDE.md` describes the
  Surge XT run).

### Step 15 (proposed): a clean repository for the new programs

Michael's decision (2026-12-27): `Ted-juh/CEditor` becomes private later, and CONspire, its modules and
HoSTage move to a new repository of their own, without CEditor's history or the dated design records.

1. A checklist first, changing nothing: what goes across (code, tests, tools, vendored libraries with
   their `VENDORED.md`, current docs), what stays (history, `docs/design/`, the old installers), and
   what breaks when it moves (the update check's address, release downloads, links in the docs, the
   design-record pointers in code comments).
2. The design-record pointers: either drop them or rewrite them to a short "why" in the comment itself.
   Michael chooses.
3. The owner makes the repository and its name. Then one import commit from `conspire`, and the
   checklist's links fixed.
4. Licence and notices carried across unchanged (section 10).

**Done when:** the new repository builds and its tests pass from a fresh clone, and nothing in it names
the old repository except where on purpose.

### Step 16 (proposed): a clean start on the owner's PCs

Michael's goal (2026-12-27): no trace of CEditor or the old HoSTage on his Windows and Linux PCs, then
fresh installs of CONspire, HoSTage and INFOrmant.

1. A script that lists every old trace (data folders, settings, installed programs and their
   uninstallers, exported plug-ins, shortcuts, file associations, menu entries, downloaded toolchains),
   with where each name comes from in the old code. It removes nothing.
2. Removal only when asked, only after the converter (#96) has copied what he keeps, and through each
   program's own uninstaller. It never touches the new programs' folders.
3. The copies are the test material for the fresh installs.

### Step 17 (last): our own code in place of choc and libremidi

Michael, 2026-12-27: "Keep it for last step.. first get it working with open source." Every program is
built and working on choc (window and web view) and libremidi (MIDI ports) first. Only then are they
replaced, one at a time, by code of our own:

1. Our own MIDI layer for Windows (WinMM) and Linux (ALSA), as another implementation of
   INFOrmant's `MidiSystem.h` (#138), held to the same tests (`INFOrmantMidiLoop` drives any
   implementation), and compared side by side with libremidi on Michael's synths and interfaces before
   libremidi goes. JACK was dropped from INFOrmant on 2026-12-27 and is not planned back.
2. Our own window and web view (WebView2 on Windows, WebKitGTK on Linux), the same way.

**Done when:** no program needs choc or libremidi, the same tests pass, and Michael's hardware checks
pass on both. Until then the vendored copies stay, patched where needed and recorded in their
`VENDORED.md`.

## 10. Licences

- Everything is under AGPLv3 today because of JUCE (`docs/license-decision.md`). That stays so until the
  owner changes it.
- When CONspire no longer contains JUCE, the owner can choose its licence and decide whether the source
  is open. Versions already published stay under AGPLv3. To change the licence, the owner must hold the
  rights to all of the code. Check `git log` for authors other than the owner and the agents before
  counting on it.
- HoSTage keeps JUCE until step 14 is done (or for good, if decision 2 is no). Until then JUCE's licence
  applies to it. JUCE's free commercial licence (Starter) has a revenue limit. The first version of this
  plan said $20,000 a year; check the current number on JUCE's site.
- HoSTage also uses Ableton Link, which needs Ableton's permission in a closed program. This has nothing
  to do with JUCE.
- `docs/license-decision.md` says that selling requires a paid JUCE licence. That is out of date.

## 11. How to work with the owner

- Michael prefers working code over long design discussions. English is not his first language, so keep
  messages and interface text plain.
- Run the tests that cover your change, then push. He runs the full suites at home.
- He tests on Windows and with real synths. Say clearly what you could not test.
- Don't ask the same question twice. If something is not decided, take the proposal in this document,
  say so, and go on. The exceptions are the questions in section 12 that have a "before".

## 12. Questions for the owner

1. Are the program names and the technical names in 8.1 final, and have they been checked in a
   trademark register? (before step 5)
2. Are the four open branches merged or closed? (before step 5)
3. Must CONspire, its modules and HoSTage keep working on Linux and macOS? The proposal is yes: portable
   code, tested on Windows and Linux, and macOS confirmed on a Mac before it is promised. (before step 3)
4. Do steps 3 and 4 work well enough to go on without JUCE? (decision 1, after step 4)
5. May Build product be removed? (before step 6)
6. Can LV2 be dropped, for export and for hosting? (before step 12)
7. Should HoSTage lose JUCE too? Its own program before step 13; the worker is decision 2, inside
   step 14.
8. Does the repository become private, and where do public downloads go? (before the first release)

## 13. Prompt to start with

```
Read CLAUDE.md and docs/design/modus-operandi-modules.md. The program is in beta, so backwards
compatibility is not needed.

Do step 1 only, on a new branch. Check the file references against the current code first, and
tell me if something is different. Don't start any GitHub Actions run. Push, open a draft pull
request, and tell me what I should check.
```

For the next steps, use the same prompt with the next step number. For step 5, add: "The names in
sections 3 and 8.1 are confirmed and checked."
