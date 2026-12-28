# Porting HoSTage's service off the old framework

HoSTage is the instrument host (`CE/src/InstrumentHost/`). Its heart is one class,
`InstrumentHostService`: a 2,931-line header and a 30,238-line .cpp. This folder, `CE/hostage/`, is
the program on our own code, laid out as `CE/conspire/` is. The header is ported
(`src/HostService.h`, compiling on its own); this page is the rules for porting the .cpp, which
several agents do at once, one range each.

**Rules that are not negotiable**

- Never open, read, copy, translate or paraphrase anything in the `JUCE/` folder. Read our own old
  code in `CE/src/` as much as you like: it is what you are porting. Where you need something the
  old framework gave, write it yourself, small, for what HoSTage uses.
- No file in `CE/hostage/` may contain the old framework's name in any case, comments included
  (`cmake/CheckNoJuce.cmake` checks every `.h`, `.cpp`, `.txt` and `.cmake`; this `.md` and
  `tools/*.py` are not checked). Write "the old framework" where a comment needs to say it.
- Keep every name: classes, methods, members, locals, commands, JSON keys. Keep every comment: they
  are load-bearing history. Change a comment only where it named the old framework or a type that
  is gone, and then say `ported:` and what it is now.
- Speed over tests: your range compiles (`cmake --build`), the no-old-framework check passes, and the
  one or two things you changed in kind (a hash, a file format) are said in your commit. No test
  suites.
- Do not edit `src/HostService.h` without saying so to the others: it is shared. A declaration you
  need that is missing goes in, in its old place, and your commit says so.

## Building

```bash
cmake -S CE/hostage -B build/hostage -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/hostage
ctest --test-dir build/hostage --output-on-failure    # HoSTageHeader, HoSTageHasNoJuce
```

Do not edit `CMakeLists.txt`: add `cmake/range_<n>.cmake` (a glob picks it up) with
`add_library (hostage_range_<n> OBJECT src/HostService_<n>.cpp)` and
`target_link_libraries (hostage_range_<n> PRIVATE hostage_core)`. Your .cpp includes
`HostServiceAll.h`, which includes every ported header, so every type the header declares is complete. Until the rack, audio and
library are ported, a range will not link on its own; it must compile. While a type is only
declared (below), keep the code that needs its members compiling by porting that header too, or
leave the function with `// PORT: needs <type>` and a body that does nothing, and list it in your
report. Never leave a range that does not compile.

## Layout

| File | What |
| --- | --- |
| `src/HostService.h` | the class, ported. `InstrumentHostService` keeps its name. |
| `src/HostTypes.h` | what replaces the old framework's small things: `fs`, `Post`, `StringList`, `Box<T>`, `ScopedValueSetter`, `ScopeGuard`, `JobThread`, `MidiSource`, `isPositiveAndBelow`, `approximatelyEqual`, `loadFileAsString`, `writeTextAtomically`, `pathText`; and it brings in `cb`, `cv`, `txt` and `values`. |
| `src/HostForward.h` | every type the header names and does not have yet, declared, with its owner. |
| `src/HostServiceInternal.h` | the .cpp's file-local helpers that more than one range calls (below). |
| `src/*.h` | the small headers the service includes, ported (list at the end). |
| `tools/dejuce.py` | a first pass for a range: `python3 CE/hostage/tools/dejuce.py <old range> <new file>`. It rewrites the types and the common methods by table and marks every line it could not finish with `/*PORT*/`. Then you finish each marked line by hand. It is a regex table: check what it wrote. |
| `cmake/CheckNoJuce.cmake` | the check, a copy of CONspire's. |

Shared pieces live in `CE/core`: `cb/Text.h` (`conspire::txt`: the old string methods as functions,
same names), `cb/Values.h` (`conspire::values`: lenient reads of a `cv::Value`), `cb/Files.h`,
`cb/Time.h`, `cb/Uuid.h`, `cb/Result.h`, `cb/ProcessLock.h`, `cm/MidiMessage.h`, `cm/MidiSystem.h`,
`co/OscService.h`, `cl/LicenceStore.h`. Everything in HoSTage is in `namespace conspire::host`,
which has `using namespace conspire::values` and the `txt` and `fs` names.

## The type map

Each row: the old way, an example from the old .cpp (line number in
`CE/src/InstrumentHost/InstrumentHostService.cpp`), and the same line ported.

| Old | New | Example |
| --- | --- | --- |
| `String` | `std::string` (UTF-8), methods become `txt::` functions of the same name | 21236 `part->keyScale.containsIgnoreCase("minor")` → `txt::containsIgnoreCase (part->keyScale, "minor")`; 9047 `cmd.upToFirstOccurrenceOf ("OnSurface", false, false)` → `txt::upToFirstOccurrenceOf (cmd, "OnSurface", false, false)`; `s.isEmpty()` → `s.empty()`; `s.getIntValue()` → `txt::intValue (s)`; `String (n)` → `std::to_string (n)` or `txt::fromDouble` |
| `var` | `cv::Value` | 911 `payload.getProperty ("cmd", {}).toString()` → `textOf (prop (payload, "cmd"))`; 1039 `payload["partId"].toString()` → `textOf (prop (payload, "partId"))`; `(int) payload["x"]` → `intOf (prop (payload, "x"))`; `(bool)` → `boolOf`; `(double)` / `(float)` → `doubleOf`; 2843 `placement.isVoid()` → `placement.isNull()` |
| `var::hasProperty`, `getDynamicObject`, `getArray` | `hasProp`, `objectOf`, `arrayOf` | 74 `fields.hasProperty ("oscCues")` → `hasProp (fields, "oscCues")`; 317 `if (auto* obj = value.getDynamicObject())` → `if (auto* obj = objectOf (value))`; 325 `value.getArray()` → `arrayOf (value)` (never on a temporary: it is deleted for one) |
| `DynamicObject` | `cv::Object`, `set` | 464 `auto* both = new DynamicObject(); both->setProperty ("chordFollow", fx.chordFollow);` → `cv::Object both; both.set ("chordFollow", fx.chordFollow);` and `cv::Value (std::move (both))` where the var was made |
| `Array<var>` | `cv::Array` (a vector of `cv::Value`) | 3034 `Array<var> parameters;` → `cv::Array parameters;`, `.add (x)` → `.push_back (x)` |
| `JSON::parse`, `JSON::toString` | `fromJson`, `toJson` (`values`), or `cv::parse` / `cv::write` | 1935 `JSON::parse (file)` → `fromJson (loadFileAsString (file))`; 10202 `JSON::toString (one.toVar())` → `toJson (one.toVar())` |
| `Array<T>`, `StringArray` | `std::vector<T>`, `std::vector<std::string>` (`StringList`); `txt::` list functions | 358 `arp.velocityPattern.add (...)` → `.push_back (...)`; 10892 `StringArray::fromTokens (value, ",", "")` → `txt::tokens (value, ",", "")`; 6631 `omitted.joinIntoString(", ")` → `txt::join (omitted, ", ")`; `.size()` is `size_t` now: cast where it meets `int`; `getReference (i)` → `[i]`; `remove (i)` → `erase (begin() + i)` |
| `StringPairArray` | `std::map<std::string, std::string>` | 12913 `StringPairArray out; out.set (id, name);` → `std::map<std::string, std::string> out; out[id] = name;` |
| `SortedSet<int>` | `std::set<int>` | header `userSurfaceHeard` |
| `File` | `fs::path`, read and written through `cb` | 113 `options.dataDirectory.getChildFile ("input-connections.xml")` → `options.dataDirectory / "input-connections.xml"`; `existsAsFile()` → `fs::is_regular_file (f)`; `loadFileAsString()` → `loadFileAsString (f)`; 1930 `writeTextAtomically (file, ...)` stays (HostTypes.h, makes the folder); `createDirectory()` → `fs::create_directories (d, error)`; `getFileName()` → `pathText (f.filename())`; `getParentDirectory()` → `parent_path()`; `getFullPathName()` → `pathText (f)` (UTF-8: never `.string()` on Windows) |
| `Time` | `cb/Time.h` | 8313 `Time::currentTimeMillis()` → `cb::nowMs()`; 978 `Time::getMillisecondCounterHiRes()` → `cb::counterMs()`; 8961 `Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S")` → `cb::formatted (cb::nowMs(), "%Y%m%d-%H%M%S")`; 2354 `Time::getCurrentTime().toISO8601(true)` → `cb::iso8601 (cb::nowMs())` |
| `jlimit`, `jmax`, `jmin` | `std::clamp`, `std::max`, `std::min`, or `clampTo (lo, hi, v)` for the old argument order | 603 `jlimit (0.0f, 1.0f, (float) (double) payload["chance"])` → `clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "chance")))`; 8192 `jmax (1, section.bars)` → `std::max (1, section.bars)`. `std::clamp` asserts `lo <= hi`; the old one did not: use `clampTo` where `hi` can be below `lo` (8640) |
| `roundToInt`, `isPositiveAndBelow` | `roundToInt` (`values`), `isPositiveAndBelow` (HostTypes.h) | 6578 and 1952 unchanged but for the prefix |
| `Uuid().toDashedString()` | `cb::uuid()` | 666 `articulation.articulationId = cb::uuid();` (`cb::uuidHex()` for the undashed form) |
| `MemoryBlock` | `std::vector<std::uint8_t>`; `std::string` where it only carries text | 5840 `MemoryBlock blob;` → `std::vector<std::uint8_t> blob;`; 2953 `blob.toBase64Encoding()` → `cb::toBase64 ({ (const char*) blob.data(), blob.size() })`; 6000 `bytesA.fromBase64Encoding (blobA)` → `auto bytesA = cb::fromBase64 (blobA); if (! bytesA) ...`. The old framework's own base64 had a size prefix ("123.xxxx"); the state blobs HoSTage writes are its own: check which kind a stored blob is before decoding it (the rack's `cr::stateHash` and the library store decide this, not you) |
| `SHA256` | `cl::sha256Hex` (`cl/Sha256.h`) | 1961 `SHA256(data.getMemoryBlock()).toHexString()` → `cl::sha256Hex ({ (const char*) data.data(), data.size() })` |
| `MidiMessage` | `cm::MidiMessage` (`cm/MidiMessage.h`): same factory and reader names | 124 `MidiMessage::noteOn (channel, pitch, (uint8) velocity)` → `cm::MidiMessage::noteOn (channel, pitch, (std::uint8_t) velocity)` |
| `MidiBuffer` | `cm::MidiBuffer` on the main thread; the rack's `cr::MidiEvents` on the audio thread | 130 `MidiBuffer midi; midi.addEvent (m, 0);` → `cm::MidiBuffer midi; midi.addEvent (m, 0);` |
| `MidiInput`, `MidiOutput`, `MidiDeviceInfo`, `MidiDeviceListConnection` | `cm::MidiSystem::Input`, `::Output`, `cm::LivePort`, the system's port-change callback (`std::shared_ptr<void>` member keeps it) | 12644 `midiInputListener = MidiDeviceListConnection::make ([this] { ... });` → the `cm::MidiSystem` callbacks' port-change hook, its token stored in `midiInputListener`. A callback's `MidiInput* source` is a `const MidiSource*` now (name, identifier) |
| `MessageManager::callAsync` | `post (...)` (the service's, from `Options::post`) | 8913 `MessageManager::callAsync ([this, token, results = std::move (results)] () mutable {...});` → `post ([this, token, results = std::move (results)] () mutable {...});` |
| `Timer::callAfterDelay` | `postAfter (ms, ...)` | 11751 `Timer::callAfterDelay (500, [next] { (*next)(); });` → `postAfter (500, [next] { (*next)(); });` |
| `ThreadPool` (1 thread) | `JobThread` | 8909 `readinessWorker = std::make_unique<ThreadPool> (1);` → `std::make_unique<JobThread>()`, `addJob (...)` unchanged. Its destructor drops jobs not started and joins the one running |
| `ScopedValueSetter`, `ScopeGuard` | the same names in HostTypes.h | 921 `const ScopedValueSetter<bool> handlingScope (handlingCommand, true);` (prefix only) |
| `Result` | `cb::Result` | 13120 `return Result::fail ("Invalid backing file reference.");` → `return cb::Result::fail (...)`; `wasOk()`, `failed()`, `getErrorMessage()` as before |
| `InterProcessLock` | `cb::ProcessLock` | 57, used by `withHardwareClaimLock` (ported: HostServiceInternal.h) |
| `SystemStats::getEnvironmentVariable` | `std::getenv` | 914 `const auto marker = std::string (std::getenv ("HOSTAGE_PACKAGE_READY_FILE") ? std::getenv ("HOSTAGE_PACKAGE_READY_FILE") : "");` or `cb::pathFromEnvironment` for a path |
| XML (`parseXML`, `XmlElement`) | `cv::Value` in JSON | 113: the input/output connection maps (`InterfaceChannelMap.h`, `InterfaceMidiMap.h`) are `toValue()` / `read (cv::Value)` now; the files become `input-connections.json` and `output-connections.json`. The old `.xml` files are not read: the owner waived that |
| `AudioProcessor` | `cr::Processor` | 94 `prewarmWorkerEditorIfIdle (AudioProcessor* processor, ...)` → `cr::Processor*`; 9413 `instrument->getStateInformation (state)` → `const auto state = instrument->getState();` (a `std::vector<std::uint8_t>`); `setStateInformation (d, n)` → `setState (d, n)` |
| `AudioProcessorParameter` | `cr::Parameter` | `resolveParameter` |
| `AudioDeviceManager`, `AudioDeviceSetup`, `AudioProcessorPlayer` | `ca::AudioSystem` (`deviceManager`), `ca::AudioDevice` (`audioDevice`), `ca::AudioSetup`, `ca::AudioCallback` (`player`) | 1630 `device->getOutputChannelNames().size()` → the open `ca::AudioDevice`'s info. The audio port says the method names |
| `jassert`, `DBG` | `assert`, nothing | |
| `JUCE_WINDOWS`, `JUCE_MAC`, `JUCE_LINUX` | `_WIN32`, `__APPLE__`, `__linux__` | `#if defined (_WIN32)` |

## Patterns the header uses

**`Box<T>`** (HostTypes.h) holds a member whose type is only declared: `Box<LibraryStore>
libraryStore;`. Use it as a pointer: `libraryStore->find (id)`, `*rack`. A `Box` is never empty.
Where the old code had `std::optional<T>` of such a type, it is `std::optional<Box<T>>`:
`showCapture->get()->...`, and `showCapture.emplace ()` makes one. The constructor, destructor and
everything that copies a Box must see `T` complete: they are in `HostService_1.cpp`, which includes
every header that defines one. Members that became Boxes: `deviceGate`, `silentClock`,
`inputHolds`, `expectedAudioSetup`, `loopbackProbe`, `practiceSession`, `inputSignalProbe`,
`lineCheckProbe`, `tablet`, `bandFollower`, `discovery`, `catalog`, `rack`, `library`,
`libraryStore`, `libraryView`, `performanceRecordingTake`, `PerformanceReplayRuntime::take`,
`Options::playerTemplate`, `PartParameters::inventory`, the `binding` of `BindingRangeCapture`,
`SurfaceFaderPickup` and `PickupRuntime`, and `HardwarePatchSend::rules` (`handshake::Rules`); optional ones: `beforeInputLearn`,
`beforeProbe`, `showCapture`. So in the .cpp, `rack.getPart (id)` is `rack->getPart (id)`,
`library.allRecords()` is `library->allRecords()`, and `binding.rangeMin` is `binding->rangeMin`.

**`libraryStore`** was made with `{ options.libraryBusyTimeoutMs }` in the header; the
constructor's initializer list does that now (`HostService_1.cpp`).

**Nested types lifted.** A nested type cannot be declared from outside its class, so four were
lifted, and their owner brings each back with a `using`:
`InstrumentRackHost::ShowCapture` → `RackShowCapture`, `LibraryStore::SyncReport` →
`LibrarySyncReport`, `HardwarePageProfile::Control` → `HardwarePageControl`,
`perf::MidiCaptureJournal::Event` → `perf::CapturedMidiEvent`; and `MidiSendProcessor::Sink` →
`MidiSink`. `licensing::` is `cl::`; `osc::OscService` is `co::OscService`.

**Inline bodies moved out of the header**, because they reached into a type that is only declared.
Each goes into the range named, word for word as it was:

| Declaration | Old body | Goes in |
| --- | --- | --- |
| `cr::Graph& getGraph()` | `return rack.getGraph();` | `HostService_1.cpp` |
| `perf::PerformanceEngine& getEngine()` | `return rack.getEngine();` | `HostService_1.cpp` |
| `void post (work)`, `void postAfter (ms, work)` | new: `options.post` (inline when unset), `options.postAfter` (else `post`) | `HostService_1.cpp` |
| `bool saveLibrary()` | `return syncLibrary (false).ok();` | `HostService_6.cpp` (beside `syncLibrary`) |
| `PickupRuntime::matches (const ControlSlot&)` | the old header's body (`InstrumentHostService.h`, `struct PickupRuntime`) | `HostService_7.cpp` (beside `refreshMidiPickups`) |

**Messages and timers.** The service never blocks the main thread and never owns a timer. The
program gives it `Options::post` (run this on the main thread, soon) and `Options::postAfter`, as
CONspire's Session is given `post`. `showOsc` is a `co::OscService` constructed with the service's
`post`.

**Changed in kind, once.** Say so in the commit that does it:
- `SessionRecovery::hashState` is FNV-1a 64 now (the old digest was the old framework's); a
  recovery state written before reads as "changed" once.
- The hardware claim lock's name hashes the path with FNV-1a.
- Channel and MIDI port maps are JSON, not XML (above).

## The ranges

The old .cpp cut into eight files of whole functions. Line numbers are the old file's, inclusive.
Each file starts with `#include "HostServiceInternal.h"` (which includes `HostService.h`) and the
ported headers it needs, and is `namespace conspire::host { ... }`.

| File | Old lines | What |
| --- | --- | --- |
| `src/HostService_1.cpp` | 1–3021 | includes and file-local helpers (41–749: hardware claim lock, show cues, clip patterns, editor prewarm, stage lock lists, `editorOnlyRefusal`, `editLabel`, `stripHistoryRuntime`, `applyArpFields`, `applyMidiFxFields`, hardware patch names, `applyNoteModuleFields`, command-sequence checks); constructor and destructor (102–227); command sequences (751–907); `handleCommand`'s dispatcher (909–1167 and 10832–10834); groups A–D (1168–3021). Also the moved bodies above. |
| `src/HostService_2.cpp` | 3022–6042 | groups E, F, G |
| `src/HostService_3.cpp` | 6043–8976 | groups H, I, J |
| `src/HostService_4.cpp` | 8977–13056 | groups K, L; then `orderedPartPresets` (10837) … session restore and recovery, editors, line check, input learn, interface connections, feedback finder, talkback, audio devices and preferences, loopback probe, MIDI outputs and port learn, through `pollMidiPortLearn` (ends 13055) |
| `src/HostService_5.cpp` | 13057–17534 | OSC outputs, backing files, link and clock, hardware ports, pages, discovery, reads, writes and panels, microtuning, `stopAudio`, host project, runtime, edit history, placement, swaps and page copies, chain parameters, virtual parameters, modulation routes, MIDI LFOs, envelopes, MSEGs, random modulators, mapped bindings, `ensureLibrary`, state folders, substitutions, analysis, audition (`auditionPhraseNotes` 16981), morph, recording selection, surface browse |
| `src/HostService_6.cpp` | 17535–22495 | `libraryAvailability`, `syncLibrary`, catalogue, rack captures, `emitLibrary`, preset and program scans, beatbox, build pads, preset audition, sound comparison, library loads (preset, chain, rack), soundcheck, changes, surface cues and meters, setlist preloads, failover, surface slots and layouts, Mackie section, surface pages, pads and controls, tool pages, `recompilePerformance`; the capture helpers (anonymous namespace, 21265–21458: keep them in this file) and retrospective clips, freeze, MIDI loops, range capture, macro learn, gesture recording, through `cancelGestureRecording` |
| `src/HostService_7.cpp` | 22496–26790 | performance recording and replay, gesture lanes, automation, show MIDI cues, scenes and morphs, arrangement, setlist, clip fills, step FX, engine events, MIDI activity, module presets, response profiles, user surface, parameter favourites, learn, pickups, controller events, chord modules, SysEx patch capture and send, preset pages, practice, parameter events, editor pane, snapshots and artwork, plug-in folders and scans, `emitState`, `emitStateSoon`, `emitError`, `buildStatePayload` (ends 26788) |
| `src/HostService_8.cpp` | 26791–30238 | surface transport, clips and lanes, script events and actions, restore report, safe mode, platform report, hosting incidents, support bundle, hardware surface ownership (`hardwareClaimIsLive` 27382 stays here), exposed macros, scenes by index, master level, latency, offline render, players and product builds, creator licence, legacy data, shows (`showDigest` 28360 stays here), gigs (`handleGigCommand`, `handleShowCommand`), reliability, `routePlayingMidi`, MIDI health, licence, performance save and revisions, scan paths |

**Helpers more than one range calls** are declared in `HostServiceInternal.h`, out of their
anonymous namespace, and defined once: `withHardwareClaimLock` and `hardwareClaimMutex` are
already ported there; `removeUnusedClipPattern` (used 7706, 21964), `prewarmWorkerEditorIfIdle`
(11748, 20008), `stripHistoryRuntime` (14153), `applyArpFields` and `applyMidiFxFields` (8535,
8603, 8657), `applyNoteModuleFields` (8670), `hardwarePatchTarget` (10122, 10838, 10918, 26180),
`hardwareInstrumentName` (10808), `sequenceDefinition` (20488) are defined in
`HostService_1.cpp`; `auditionPhraseNotes` (used 17030, 18598) in `HostService_5.cpp`, no longer
`static`. `updateShowCues` is a template used only in range 3 (8081, 8284): move it there, in an
anonymous namespace. The rest of the file-local helpers are used by one range and stay in it.

## handleCommand's groups

`handleCommand` (909–10834) is one `if (cmd == "...") { ...; return; }` after another. It is cut
into twelve functions, declared in the header. The preamble (909–1167: reading `cmd`, the handling
scope, the stage lock, editor-only refusals, the sequence and history guards) stays in
`handleCommand`, followed by

```cpp
    if (handleSurfaceCommands (cmd, payload)) return;
    if (handleInputCommands (cmd, payload)) return;
    // ... in the order of the table ...
    if (handleModuleCommands (cmd, payload)) return;

    emitError ("Unknown instrument-host command: " + cmd);
```

The guards (`ScopeGuard`s for history and sequence recording) are locals of `handleCommand`, so
they still run around every group. Nothing a group uses comes from the preamble but `cmd` and
`payload`. In each group: the body is the old lines as they were; every `return;` that leaves the
command (not one inside a lambda) becomes `return true;`; the function ends with `return false;`.

| Group | Function | Old lines | Commands |
| --- | --- | --- | --- |
| A | `handleSurfaceCommands` | 1168–1541 | performance recording and replay, surface pages, control page presets, user surface |
| B | `handleInputCommands` | 1542–1971 | plug-in notices, scan paths, quarantine, input learn, line check, MIDI port learn, named MIDI and inputs, live inputs, feedback finder, talkback, solos, sample parts and kits |
| C | `handlePartCommands` | 1972–2597 | add, remove, move, focus parts; artwork, canvas; OSC output; band, tablet, link, clock; audio devices, round trip; MIDI inputs; `hostNote`; editors; `editSelectedParts` |
| D | `handlePartSettingsCommands` | 2598–3021 | MIDI rules, Scala and microtuning, mixer, plug-in swap, load and unload instrument, practice, part files, panic, MIDI issues |
| E | `handleParameterCommands` | 3022–3943 | parameters, gestures, control pages, slots and layouts, learn, Mackie section, favourites, host project, product build, creator licence |
| F | `handleModulationCommands` | 3944–5441 | effects, insert lanes, layer groups, range capture, macros, modulation routes, MIDI LFOs, envelopes, MSEGs, random modulators |
| G | `handleRoutingCommands` | 5442–6042 | buses, returns, sends, monitor pan, extra outs, hardware config, programs, patches, handshake |
| H | `handlePatternCommands` | 6043–7633 | transport, tempo, grooves, gesture shapes, drum backing, beatbox, kits, pattern energy, patterns, variations, lanes, steps, locks |
| I | `handleSceneCommands` | 7634–8512 | clips, fills, recent MIDI capture, freeze, MIDI loops, gesture recording, capture, scenes, setlist, section markers, backing files, arrangement, rehearsal |
| J | `handleRigCommands` | 8513–8976 | arp and MIDI FX, MIDI module slots, master EQ and levels, outputs, surface ownership, hosting incidents, safe mode, recovery, failover, licence, Windows readiness (8904–8924, `#if defined (_WIN32)`), support bundle |
| K | `handleLibraryCommands` | 8977–10576 | library, surface browse, discover and meters, recording preview, similar sounds, families, substitutes, versions, morph, audition, analysis, smart collections, library paths, state folders, user presets, chain and rack saves, metadata, duplicates, hidden and removed, preset audition, sound comparison |
| L | `handleModuleCommands` | 10577–10831 | key chords, module presets, part key, response profiles, articulations, chord steps, preset walk |

Groups A–D are in range 1, E–G in 2, H–J in 3, K–L in 4.

## Types the header only declares, and who ports them

`src/HostForward.h` declares them. A port that defines one keeps the name and namespace there.

| Owner | Types | Old headers |
| --- | --- | --- |
| The rack (`CE/core/rack`, `cr`) | `cr::RackHost` (as `InstrumentRackHost`, keeping its public method names), `cr::Processor`, `cr::Parameter`, `cr::Graph`, `cr::MidiInputHolds`, `RackShowCapture`; and the rack model `cr::RackPart`, `EffectSlot`, `ControlBinding`, `ControlSlot`, `ControlPage`, `Macro`, `Performance` | `InstrumentRackHost.h`, `RackProcessors.h` (`MidiSendProcessor` takes a `MidiSink`), `RackModel.h`, `MidiInputHolds.h` |
| The rack model, HoSTage's side (a `RackModelExtras.h` here) | `PerformanceTake`, `PresetAuditionSettings`, `ModulationRoute`, `MidiLfo`, `EnvelopeGenerator`, `MsegGenerator`, `RandomModulator`, `ParameterDescriptor`, `ParameterInventory`, `PartParameterSync`, `handshake::Rules` | the rest of `RackModel.h`, `ParameterModel.h` (+ .cpp), `SysexHandshake.h`, `SetlistSoundcheck.h` |
| Audio (`CE/core/audio`, `ca`) | `ca::AudioSystem`, `ca::AudioDevice`, `ca::AudioCallback`, `ca::AudioSetup`; HoSTage's own `StandaloneOutputGate`, `SilentRackClock`, `InputSignalProbe`, `AudioLoopbackProbe`, `SnapshotStore` | `StandaloneAudioContinuity.h`, `InputSignalProbe.h`, `AudioLoopbackProbe.h`, `SnapshotStore.h` (+ .cpp); `ListenDevice.h`'s PipeWire listen route |
| The plug-in worker | `PluginCatalog`, `PluginClassRecord`, `PluginScannerCoordinator`, `EditorImage`; `PluginWorkerBoundary` (used by `prewarmWorkerEditorIfIdle`) | `PluginCatalog.h`, `PluginScannerCoordinator.h`, the editor pane, `EditorSnapshot.h`, `PluginWorkerBoundary.h`, `LiveWorkerDiagnostics.h`, `PluginWorkerCrashDumps.h` |
| The library | `Library`, `LibraryStore`, `LibraryRecord`, `LibraryQuery`, `LibrarySyncReport`, `SonicProfile`, `ModuleRecord`, `SoundMatch`, `LibraryAvailability` | `Library.h` (+ .cpp), `LibraryStore.h` (+ .cpp, SQLite), `SonicProbe.h`, `SonicAnalysisJob.h`, `SonicAnalysisWorker.h`, `VendorPresetDiscovery.h`, `PatchDiff.h` |
| Hardware | `HardwarePageProfile`, `HardwarePageControl`, `HardwareDiscovery` | `HardwarePageProfile.h`, `HardwareDiscovery.h` (over `CE/core/deviceprofile`) |
| Performance (`CE/src/Performance`, `conspire::perf`) | `PerformanceEngine`, `CapturedMidiEvent`, `Scene`, `Arrangement`, `Lane`, `Microtuning`, `MidiFxSettings`, `BackingStem`, `ShowOscCue`, `ShowMidiCue`, `Quantize` (`enum class : int`), and what the .cpp uses besides (`ArpSettings`, `NoteModuleSettings`, the pattern model, transport); `practice::Session` | `PerformanceEngine.h`, `PatternModel.h`, `Transport.h`, `MidiCaptureJournal.h`, `Microtuning.h`, `MicrotuningMidi.h`, `BuildPatternTools.h`, `PracticeSession.h` (+ .cpp) |
| Network | `TabletRemote`, `BandFollower` (a small HTTP server and client: `co` has UDP only, so a TCP socket first) | `TabletRemote.h`, `BandFollower.h` |
| Product and shows | `player::Template`, `player::Request`, `product::Request` | `PlayerCreator.h`, `ProductBuilder.h`, `HostShow.h`, `HostageManifest.h`, `GigHistory.h`, `OneShotSampler.h`, `FeedbackFinder.h` |
| Here, only the header so far | the .cpp of `PlatformMatrix`, `SurfaceProfile`, `SupportBundle` (its zip writer: write our own, stored entries are enough) | `PlatformMatrix.cpp`, `SurfaceProfile.cpp`, `SupportBundle.cpp` |

**Ported already, in `src/`:** `InterfaceChannelMap.h`, `InterfaceMidiMap.h` (JSON now),
`HostEditHistory.h`, `ListenDevice.h`, `MidiPickup.h`, `SurfaceBrowse.h`, `LineCheck.h`,
`MackieControl.h`, `RecentPlay.h`, `Ctrl49PresetBrowser.h`, `Ctrl49Protocol.h` (+ .cpp),
`Ctrl49ScreenLayout.h`, `ActiveHostingMarker.h`, `SafeMode.h`, `SessionRecovery.h`,
`SoundcheckMeter.h`, `LinkSession.h`, `PlatformMatrix.h`, `SurfaceProfile.h` and `SupportBundle.h`
(each + .cpp; the bundle's zip is `ZipWriter.h`, ours, stored entries), `SurfaceBrowse.cpp`,
`Ctrl49RackDisplay.h` and `Ctrl49PerformanceDisplay.h` (+ .cpp), `TabletRemote.h` and
`BandFollower.h` (over `co::TcpServer` / `co::TcpSocket`, `co/Tcp.h`). Licensing is `cl`
(`CE/core/licensing`), OSC and TCP are `co`.

## What will be hard

- **The rack model.** The rack port (`cr/RackModel.h`) types the parts, chains, sends, macros and
  pages, and carries the performance system and the modulation sources as plain `cv::Value`. The
  service reads them typed everywhere (`rig.patterns`, `rig.clips`, `rig.midiLfos`,
  `part.midiFx.arp`...). Before ranges 2, 3, 5, 6 and 7 can compile, someone writes those types on
  HoSTage's side and a typed view over the rack's `cv::Value` (read on load, written back on
  change), or the rack types them. Agree which before porting those ranges.
- **The rack's method names.** `getGraph`, `getEngine` and `ShowCapture` were not in the rack
  port's `RackHost` when this was written; the service calls about 300 rack methods. Port against
  the rack's header as it is; a missing method is the rack's to add, not yours to fake.
- **Audio.** `deviceManager`, `player` and `deviceGate` were three objects of the old framework
  wired together (the gate wrapped the player). With `ca`, the service opens an `ca::AudioDevice`
  from `ca::AudioSystem` and gives it an `ca::AudioCallback` that runs the rack; the gate and the
  silent clock are that callback's parts. Ranges 4 (`startAudio`, `restartAudioIfNeeded`, the
  loopback probe, input learn) and 5 (`stopAudio`) are most of it.
- **`Box` and `->`.** Every use of a boxed member changes from `.` to `->`. `dejuce.py` does not do
  it; the compiler finds each one.
- **`size()` is unsigned.** `for (int i = 0; i < list.size(); ++i)` warns; loops that count down or
  compare with `-1` are wrong silently. Read each one.
- **`String` was never null and always comparable with `const char*`; `var` compared loosely.**
  `payload["x"] == "on"` compared a var with text; it is `textOf (prop (payload, "x")) == "on"`
  now. `definition["id"] == step["action"]` (704) compares two values: `looselyEqual (a, b)`.
- **`var` from a `String` held text; from an `int` held a number.** The JSON the page reads must
  not change: where the old code put an `int64` in a var it is a number, not a string.
- **Platform code.** `#if defined (_WIN32)` blocks are not compiled on Linux. Read them with care:
  the Windows readiness check (8904–8924), the hardware lock, MIDI port listening.
- **The MIDI callbacks** took `MidiInput*` and compared it with the open inputs. They get a
  `const MidiSource*` now (name and identifier): compare by identifier.

Report, per range: what compiles, what is left as `// PORT:` and why, and anything changed in
kind. A build on Linux with GCC is not a build with MSVC: say so.
