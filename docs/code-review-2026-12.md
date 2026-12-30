# Code review of the framework-free C++, December 2026

A read of all the C++ under `CE/` (about 180,000 lines) after the move to our own libraries, done
on 2026-12-30, and what was fixed from it. Thirty-six findings were ranked in five groups; this
file says what each was, what changed, how it was checked, and what is still open. What is still
open is also in [Known issues](known-issues.md).

**How to read "checked".** Everything was built and tested on Linux with GCC. *Nothing here was
compiled with MSVC, and nothing behind `__APPLE__` was compiled at all.* Windows-only files that
changed were syntax-checked with MinGW, which is not MSVC. Where a fix is marked **not run**, the
code was written from reading and has never executed.

After the fixes: the whole root build passes and all 66 C++ tests pass (`ctest -C Release`).

---

## A. Features that did not work

| # | Finding | Fix | Checked |
|---|---|---|---|
| 1 | Audio backing files never played: nothing installed the rack's backing player. | New `CE/hostage/src/BackingFilePlayer.h` (disk thread, ring per stem, restarts when the transport starts from zero), installed in the service's constructor. `audiofile::Stream` reads a file a part at a time. | Test in `ExtrasWork.cpp`: refused when missing, silent while stopped, sounds and loops. |
| 2 | MIDI clock out was never sent: the clock hook was thrown away. | The service keeps the hook; `openClockOutput` calls `sendClockTo`. | Builds; not tried on a real port. |
| 3 | `ce.anim.*` never moved with the plug-in's window closed. | `PanelEngines.cpp` ticks animations on each closed dispatch and asks for the clock while one runs. | Builds; not tried in a DAW. |
| 4 | After a device, rate, buffer or talkback change the audio device ran on the output gate alone. | Every restart goes through `startAudioDevice()`, which starts the whole callback list. | Builds; not tried on a device. |
| 5 | The AU sent no MIDI out. | `AudioUnit.cpp`: `kAudioUnitProperty_MIDIOutputCallbackInfo` and `…MIDIOutputCallback`; one packet list a block. | **Not compiled** (macOS). |
| 6 | VST3 hosting on macOS was not written. | `Vst3Host.cpp`: CFBundle, `bundleEntry`, `bundleExit`. | **Not compiled** (macOS). |
| 7 | `NamedPipe.cpp` used `sigtimedwait`, which macOS lacks. | `sigpending` + `sigwait` on macOS. | **Not compiled** (macOS). |
| 8 | A link asking for a new window did nothing (Linux, macOS) or opened a bare popup (Windows). | All three web views send an outside http(s) address to the system browser; anything else does nothing. One rule: `cw::opensInSystemBrowser`. | Linux built; Windows MinGW syntax; macOS not compiled. Not clicked. |
| 9 | TyrellN6's preset name was never followed. | `HostService_6.cpp` takes the component's chunk out of the `.vstpreset` layout before looking for the name. | Builds; not tried with the plug-in. |

Backing files are WAV and AIFF only, which is what `AudioFile` reads.

## B. Crashes and hangs

| # | Finding | Fix | Checked |
|---|---|---|---|
| 10 | A Lua or Python value that holds itself (`log("x", _G)`) overflowed the stack. | Both converters: a value already being converted, anything over 64 deep, or past 4,000,000 values becomes null. | Tests in `ScriptRuntimeTests.cpp` and `PythonScriptEngineTests.cpp`. Python built by hand with `-DCONSPIRE_PYTHON=1`; it is not in the default build. |
| 11 | A Lua handler returning `{1,2,n=2}` threw into the DAW. | Mixed tables convert to an object; the conversion catches and returns null. | Test. |
| 12 | Unplugging the CTRL49 could end HoSTage. | `Ctrl49SurfaceBroker.cpp`: the display refresh's sends are guarded and retried; `parseAck` no longer throws on a damaged reply. | Test for the reply. Real unplug not tried. |
| 13 | An OSC packet with deeply nested arrays crashed the program. | `OscCodec.cpp`: at most 32 levels, else the message fails. | Test. |
| 14 | A CLAP plug-in asking for a restart while playing could crash the worker. | The restart moved out of `idle()` and runs under the same exclusion as every prepare. | Throwaway CLAP plug-in: old worker aborted, new one restarts cleanly. |
| 15 | Changing sample rate with an LV2 editor open crashed. | The worker closes the view before a prepare that replaces the instance and reopens it after. | Throwaway LV2 with an X11 UI. Test in `WorkerProgramsWork.cpp` (only bites with an LV2 that has a UI). |
| 16 | A corrupt `.vstpreset` over-read; a deeply nested `.ttl` crashed. | Bounds test fixed in `Vst3Host.cpp`; nesting capped at 256 in `Turtle.cpp`. | Tests in `TurtleWorks.cpp` and `WorkerProgramsWork.cpp`. |
| 17 | File checks could throw on a drive that is not ready. | 91 calls in HoSTage now go through non-throwing `fileExists` / `folderExists` / `pathExists` (`HostTypes.h`); the last throwing directory walk and two `temp_directory_path` calls take an error code. | Builds. Not tried on a not-ready drive. |
| 18 | A tiny JPEG with many empty scans froze the program. | `Jpeg.cpp`: a scan ends when its data is used up; at most 256 scans. | Test. The report's 7.1 s case takes 1.2 s. |

## C. Lost or broken data

| # | Finding | Fix | Checked |
|---|---|---|---|
| 19 | Text that is not valid UTF-8 made a file that would not load; a cut could split a character. | `cv::write` writes U+FFFD for a bad byte. `cb::substring`, `dropLastCharacters`, `getLastCharacters` move a cut back to the character's start. | Tests in `ValueTests.cpp`, `BaseTests.cpp`. |
| 20 | A library that could not be opened was set aside and replaced by an empty one. | `LibraryStore.cpp` tells "not a database" from "cannot read"; the second leaves the file alone and reports. | Scratch repro as another user. Not tried on Windows. |
| 21 | A removed library record that was adopted again got deleted. | `Library.cpp`: adopting clears the removal. | Test in `LibraryWorks.cpp` (fails on the old code). |
| 22 | A stale instrument or effect load could win. | The service numbers each load; one that is not the newest for its part is refused at commit. | Builds; no test. |
| 23 | Atomic writes did not flush; on Windows the replace fails while the file is open elsewhere. | `Files.cpp`: flush and sync before the rename, sync the folder (POSIX); up to five tries 30 ms apart on a sharing error (Windows). | POSIX tested. Windows part **not run**. |
| 24 | Lua tables with number keys other than 1..n lost their data. | A table is a list when its keys are whole numbers from 1 and at least half are present (holes are null); otherwise an object with text keys. | Tests. |

**Behaviour change (24):** a sparse, zero-based or mixed Lua table now reaches the host and other
languages as an object with text keys. It used to arrive as a list of nulls.

## D. Audio and MIDI

| # | Finding | Fix | Checked |
|---|---|---|---|
| 25 | One NaN sample silenced the main output until the next prepare. | `Engine.h`: a block with a non-finite sample is replaced by silence where it enters (instrument, insert, device input). `MasterEq.h` resets a band whose memory is not finite. | Test in `RackTest.cpp`. |
| 26 | Every rack edit clicked when an insert has latency. | Delay lines are kept across plans when the wire and its length are the same. | Test. A wire whose length *changes* still restarts empty. |
| 27 | Latency was read once; LV2 latency was always 0. | The rack re-reads latency on every rewire and has `RackHost::refreshLatency()`. The LV2 host reads the latency port after one silent block. | Test; throwaway LV2. **The host does not call `refreshLatency()` yet** (see open items). |
| 28 | Stuck notes when a part's MIDI source changed or went away. | `RackHost.cpp` releases the part's notes in `setPartMidiSource` and `removePart`. | Test for the source change. |
| 29 | A late MIDI event was dropped. | The event is clamped into the block. (It was one event, not the whole block, as first reported.) | Test. |
| 30 | WASAPI stop then start probably lost the device. | `Reset()` after `Stop()` on both clients. | **Not run.** Try: change the talkback input on Windows. |

## E. Security

| # | Finding | Fix | Checked |
|---|---|---|---|
| 31 | The page server could read any file on disk. | One helper, `cw::fileUnderRoot` (`cw/PagePath.h`), used by CONspire, its manual window, Forger, Interrogator, HoSTage and INFOrmant. It refuses absolute paths, `..`, drive names and anything that resolves outside the root. | Test in `WindowTests.cpp`. |
| 32 | `revealFile` could start a program on Windows and open any `.app` on macOS. | Only a file the page may read, or an export's output, is revealed; a parent is opened only when it is a folder. | Linux tested (`BridgeTests.cpp`). Windows MinGW syntax; macOS not compiled. |
| 33 | The page could grant itself any path through the open-panels list. | Only paths already allowed are stored (also for open script workspaces). | Test. |
| 34 | OSC consent was skipped for a host named `127.anything`. | Local means `localhost`, `::1`, or a strictly read `127.x.x.x`. | Test. |
| 35 | Lua left `load`, `loadfile` and `dofile` reachable. | `loadfile`, `dofile` and `string.dump` are gone; `load` takes text only. | Test. |
| 36 | The host trusted counts and offsets the worker writes in shared memory. | The host keeps its own copy of the layout, reads each count once and bounds it. | Test in `WorkerWorks.cpp`. |

Also done with these: every program's web view now refuses to navigate away from its own page
(`allowNavigation`), so another page cannot be handed the bridge; a posted bridge call no longer
runs on a bridge that has gone; the JSON writer refuses a value more than 512 deep and writes
`null` for binary inside a document; `MidiMessage::setNoteNumber` and `setVelocity` check the
size; OSC number casts are range-checked; a grant read from file is remembered.

**Behaviour changes:** a file name with a space is now served; a link in a page that leaves the
program without asking for a new window is blocked; a symlink in the web folder that points
outside it is refused.

---

## What Michael should run

**Windows** (x64 Developer PowerShell): `.\tools\scripts\home-checks.ps1 -Only cxx`, then by hand:

- HoSTage: a song with a backing file; a MIDI clock output; change buffer size and the talkback
  input while playing (4, 30); unplug the CTRL49 (12); Line Check after a device change.
- Any program: a help link that opens the browser (8); "Reveal in folder" on a saved panel and on
  an export (32).
- Save a file while another program has it open (23).

**macOS VM**: build HoSTage and the AU (`docs/mac-checklist.md`). Expect compile errors in
`AudioUnit.cpp`, `Vst3Host.cpp`, `NamedPipe.cpp`, `WebViewMac.mm` or `PlatformMac.mm`: none of
them has been compiled. Then load a VST3 in HoSTage and check the AU's MIDI out in a host.

**With Python**: a `-DCONSPIRE_PYTHON=ON` build and `PythonScriptEngineTests`.

## Still open

Two decisions were open when the review ended, and Michael made both on 2026-12-30:

- **Python scripts are held to the same rules as Lua and JavaScript.** An audit hook
  (`guard` in `PythonScriptEngine.cpp`) refuses, in the interpreters the engine makes: starting a
  program, the network, `ctypes` and native modules from outside Python's own folders, opening a
  file to write or to read outside Python's own folders, and changing files by name. Files go
  through `ce.file`. Each refusal is a `PermissionError`. Tested in `PythonScriptEngineTests.cpp`
  (eleven refusals; the library and an in-memory database still work), on Linux with Python 3.13.
  CPython does not promise the hook holds against a script written to get past it; it stops every
  script that simply tries. Python's own folders include its install prefix, which on Linux is
  `/usr`, so a script can still *read* files there.
- **The licence's update date binds.** A build released after a licence's `updatesUntil` runs as
  the free edition with that code (`LicenceStatus::State::notIncluded`); builds released up to it
  stay licensed for good. The build's day comes from `-DCONSPIRE_RELEASE_DATE`, which
  `package-installer.ps1` and `package-hostage.ps1` set to the day they run. The clock is not
  consulted. Tested in `LicensingTests.cpp`. **The Linux packaging scripts take a finished build
  and do not set the date**: configure that build with `-DCONSPIRE_RELEASE_DATE=…` first.

Found and not fixed (each is also in [Known issues](known-issues.md)):

- Latency changes after load never reach the host: the worker has no message for it, and nothing
  calls `RackHost::refreshLatency()`.
- A rack wire whose delay length changes restarts empty (one click on that edit).
- WASAPI exclusive mode with input and output both open can stop the stream.
- ALSA `stop()` can hang on a stalled device; `devices()` drops a device that is open.
- A child process's own children are not ended with it (exports: node, cmake, compilers).
- Bridge calls are accepted from any frame; responses carry `Access-Control-Allow-Origin: *`.
- Start-up failures of the web view are invisible on Windows (no message box).
- Saved window bounds are wrong for a maximised window, mixed DPI and an unplugged monitor.
- JSON objects parse in quadratic time (80,000 keys: 11 s).
- One Lua state is shared by all scripts; `collectgarbage("stop")` lets one grow memory.
- The rack's load tickets restart after `loadModel` (the service now guards against it).
- About 60 smaller findings (timeouts, leaks, duplicated helpers, thin tests) were not actioned.

Not read in the review: most HoSTage command bodies, `NoteModules.h`, `MidiFxChain.h`, most of
`DeviceService.cpp`, `SonicProbe.cpp`, `SurfaceProfile.cpp`, and the CTRL49 page logic.

## Second round, 2026-12-30: the fixes themselves, and the C++ the first round did not read

Eight read-only reviews: three of the fixes above (HoSTage and its worker; the core libraries and
the editor programs; scripting and the exported plug-in), four of `HostService_1.cpp` to
`HostService_8.cpp` read in full, and one of `NoteModules.h`, `MidiFxChain.h`, `DeviceService.cpp`,
`SonicProbe.cpp`, `SurfaceProfile.cpp` and the CTRL49 pages. The tables are what they found; "What was
done about the second round", below them, says what became of each.
"Checked" means the line was read again after the reviewer; the rest is the reviewer's reading.
Nothing was compiled for MSVC or macOS.

Not done: one reviewer was asked to try to get out of the Python guard and did not. The guard has
been read for correctness, not attacked.

### R1. Wrong in the fixes above

| # | Where | What |
| --- | --- | --- |
| R1.1 | `conspire/src/Main.cpp:316`, Forger, Interrogator; `WebViewGtk.cpp:207`, `WebViewMac.mm:216` | **The navigation block stops the page's downloads** (`blob:` and `data:` links): component export, control sets, DPD presets, the behaviour designer, the package library, custom assets. Reproduced in WebKitGTK; Windows not verified. (checked) |
| R1.2 | `hostage/src/HostService_1.cpp:2417` | **The chosen MIDI clock output is not remembered**: `asObject()` on a null value throws, so `midi-clock.json` is never written and the port listener is not refreshed. The clock runs for the session. (checked) |
| R1.3 | `hostage/src/BackingFilePlayer.h:107` | Stems rewind only on a start from stop. Play while playing, a seek and a loop jump move the clock and not the stems. (checked) |
| R1.4 | `BackingFilePlayer.h:135-255` | A rewind is served one stem at a time, so stems can start a block apart; a stem that under-runs stays behind. The last frame of a non-looping stem is not played. |
| R1.5 | `HostService_5.cpp:476-494` | The clock's ticks are sent from the audio thread at the start of each block: an OS call on the audio thread, and jitter of a block's length (10.7 ms at 512 frames). The old output sent each at its time from a thread. Three reviewers. |
| R1.6 | `worker/ClapHost.cpp:149, 549` | `latency.changed` asks for a restart; a plug-in that calls it during `activate()`, as CLAP says to, is restarted every 20 ms for ever. |
| R1.7 | `PythonScriptEngine.cpp`, `guard::install`, `guard::begin`, `guard::end` | The guard fails open: a refused hook or a failed stand-in is ignored, and `end` after `Py_EndInterpreter` can remove a new interpreter that was given the same address. |
| R1.8 | `guard::hook` | Refuses harmless reads: `mimetypes`, `zoneinfo` with a bundled Python, `platform`, all of `tempfile`, `sqlite3.connect("")`. On Windows probably `asyncio` (its socket pair binds and connects on localhost). Read roots are taken from the first interpreter's `sys.path`, which is all of `/usr`, or a host's own folders. |
| R1.9 | `core/window/src/PagePath.cpp:74` | Percent-decoding can now hand MSVC's `fs::path` bytes that are not UTF-8, which throws inside a WebView2 callback. Not compiled. |
| R1.10 | `cl/Licence.h:158`, `licensing/tools/LicenceTool.cpp`, `LicensingTests.cpp` | The tool and the older tests take the build's release day by default: a dated tool says a valid older code did not verify, and a packaging run with checks fails from 2028. `stateName` lacks `notIncluded`. |
| R1.11 | `licensing/src/LicenceStore.cpp:124-142`, `HostService_8.cpp:3207` | A `notIncluded` code cannot be installed; seats read "1 of 0"; the panel cannot show whose licence it is. |
| R1.12 | `plugin-probe/src/PanelEngines.cpp:194, 878` | Animations the native side held when the window opened are frozen, then tick on close: a one-shot writes its end value over what the user set meanwhile. |
| R1.13 | `hostage/src/Library.cpp:189` | A record adopted over its own removal is journalled as new; removed again before a write, it leaves no tombstone and comes back. |
| R1.14 | `worker/PluginWorkerMain.cpp:1285` | If the new LV2 instance fails after the view was closed, the frame keeps a null editor and the next resize dereferences it. |
| R1.15 | `NamedPipe.cpp:339` (macOS) | SIGPIPE there goes to the process, not the writing thread, and nothing ignores it. |
| R1.16 | `LuaScriptEngine.cpp:8604, 8892` | `safe_script` still accepts bytecode; only JSON's refusal of the header byte keeps it out. |
| R1.17 | `plugin-probe/src/AudioUnit.cpp:400` | The MIDI callback and its user data are two atomics, read at different moments. |
| R1.18 | tests | The two new worker checks run only with `HOSTAGE_TEST_PLUGIN` set. The stem test checks a peak, not a rewind. The NaN test passes if either of two fixes works. |
| R1.19 | `RackHost::refreshLatency` | Still called by nothing (already under "still open"). |

### R2. New, in code read for the first time

| # | Where | What |
| --- | --- | --- |
| R2.1 | `hostage/src/HostService_3.cpp:723` (`kitPad`) | **Crash**: `drums[index]` with no upper bound. A CTRL49 Groove pad at or past the pattern's drum-lane count, or a pattern with none. The old list answered null there, which the next line still expects. Two reviewers. (checked) |
| R2.2 | `core/perf/include/cp/NoteModules.h:147` | **Stuck notes**: Echo, Strum, Humanize and Length queue events by position and do not notice the clock jumping. Play, a seek or a loop while one is queued leaves a note-off minutes ahead. The arp already handles it. |
| R2.3 | `NoteModules.h:1297, 1165` | Latch or Length changed while keys are held strands those notes. |
| R2.4 | `NoteModules.h:1124, 56, 1375, 1243` | Chance keeps dropped notes as `note % 64` (a note 64 semitones away hangs); a full 192-event queue refuses a note-off silently; Latch and Length remember 32 notes and lose the 33rd. |
| R2.5 | `HostService_7.cpp:3435` | A plug-in name cut at 40 bytes mid-character; on MSVC the path may throw in every state update. |
| R2.6 | `HostService_3.cpp:2096` (`removeScene`) | The setlist's current song is not followed and a removed song's backing keeps playing. Same in the old code. |
| R2.7 | `HostService_8.cpp:48, 2835` | A failed MIDI port listing reads as every input unplugged, and releases held keys every 2 s. Plausible. |
| R2.8 | `HostService_3.cpp:2977` | Windows: the readiness check is not joined at shutdown and can post into destroyed options. |
| R2.9 | `HostService_3.cpp:3029, 2931`, `_1.cpp:2221`, `_2.cpp:1110` | HoSTage's page can still name any path: the support bundle's destination, a licence file, plug-in artwork. |
| R2.10 | `HostService_5.cpp:4644` | `findClass` without the catalogue lock, against the scan thread. |
| R2.11 | `HostService_6.cpp:1299` | `1ULL << at` with `at` up to 127: erasing step 70 mutes step 6. |
| R2.12 | `HostService_5.cpp:358` | The backing picker offers FLAC, OGG and MP3; only WAV and AIFF are read. |
| R2.13 | `deviceprofile/DeviceService.cpp:717` | A NAK re-queues every past bulk send on the role, and the chunks interleave. |
| R2.14 | `DeviceService.cpp:389` | A failed save leaves a `.tmp` that refuses every later save of that profile. |
| R2.15 | `DeviceService.cpp:544, 1385` | The whole 500-entry monitor, full hex, is sent to the page for each incoming message. |
| R2.16 | `hostage/src/Ctrl49Reducer.cpp:48` | Only 127 is read as −1; a fast turn back sending 126 would jump +126. Needs a capture. (line checked; the device behaviour is not) |
| R2.17 | lower | `HostService_1.cpp:2473` (type and aux pair in one message leaves no device), `:2038` and `_4.cpp:3588` (a failed restart is silent), `_6.cpp:1285, 4796`, `_4.cpp:119, 776, 3237`, `_3.cpp:416, 1556`, `_7.cpp:1194, 1806, 3586`, `_8.cpp:1669`, `MidiFxChain.h:913, 157`, `MidiInsertRack.cpp:182` (allocates inside the audio lock), `DeviceService.cpp:1174, 1324`, `Ctrl49PrivateInput.cpp:246` (Windows), `SonicProbe.cpp:225`, `HostService_8.cpp:137` and `cb/Files.cpp:225` (`clock_cast`, may not exist on macOS). |

Found sound, so nobody repeats it: the 91 `fileExists` replacements, `componentChunkOfState`, the
load numbering, the shared-memory copies, the kept delay lines, all ~70 callers of the changed
text functions, the JSON and JPEG changes, `PagePath`'s origin and drive checks, the AU MIDI-out
structures (from memory of the headers), and the CTRL49 pages' index handling.

### What was done about the second round (2026-12-30)

Fixed on Linux: the root build passes and all 66 tests pass, and the Python tests pass in a
`-DCONSPIRE_PYTHON=ON` build (Python 3.12 and 3.13). **MSVC and macOS have compiled none of it.**

**R1, the fixes' own faults**

| # | Outcome |
| --- | --- |
| R1.1 | Fixed. `alwaysAllowed` in `core/window/src/WebView.cpp` lets the view's own `blob:` and any `data:` address through before `allowNavigation` is asked, on all three platforms. Run in a real `cw::WebView` under Xvfb: both downloads start and save to the Downloads folder. **macOS had no download handler at all**; one is written in `WebViewMac.mm` (`WKDownloadDelegate`, into Downloads, never over a file), not compiled; `docs/mac-checklist.md` section 7 step 6 tries it. Windows: whether WebView2 raises `NavigationStarting` for a blob download is not verified. |
| R1.2 | Fixed (`cv::Value setting (cv::Object {})`). No test reaches the command. |
| R1.3, R1.4 | Fixed. `BackingFilePlayer.h` keeps one position for all stems, in device frames, and follows the transport: Play from the top restarts, any other jump moves by its length, Continue carries on, a late stem rejoins where the transport is, the last frame sounds, a short loop plays from memory. Jumps under 64 frames are ignored. Test with ramp files in `ExtrasWork.cpp`: region start, a second Play, a seek, a short loop, the last frame; ThreadSanitizer clean. |
| R1.5 | Fixed. `hostage/src/MidiClockSender.h`: the audio thread puts each message and its time in a fixed queue; a thread sends each at its time. A full queue drops ticks, never Start, Stop or Continue. Measured in a scratch program: ticks at most 1.1 ms late. The Windows part (`timeBeginPeriod`) is not compiled by MSVC. |
| R1.6 | Fixed. `latency.changed` marks the latency to be read again and restarts nothing. A throwaway CLAP that calls it from `activate()`: 196 activations before, 3 after. |
| R1.7 | Fixed. The guard asks its own hook a private question for every interpreter; unheard, or with no stand-in or no library folders, the interpreter is not made and the panel is told "Python scripts are switched off here: …". Interpreters are known by id, which CPython never reuses. |
| R1.8 | Fixed, but for two refusals kept on purpose. Reads allowed besides Python's library: the time-zone folders, the files `mimetypes` knows, `os-release`, `SystemVersion.plist`, `/etc/localtime`. Read roots are the standard library's folders only. `sqlite3.connect("")` is allowed. **Kept refused**: a socket bound or connected on this computer, so `asyncio` and `socket.socketpair()` do not work in a panel script on Windows (allowing it would let a script reach any local service); and `file::memory:` database addresses. `tempfile` stays refused, with a message that says so. |
| R1.9 | Fixed. `PagePath.cpp` refuses decoded text that is not UTF-8. The MSVC throw itself was never seen. |
| R1.10 | Fixed. The tool and the tests that are not about build dates pass `released = 0`; `stateName` knows `notIncluded`. |
| R1.11 | Fixed. A genuine code this build reads as `notIncluded` is stored and kept; seats read the count bought; the payload carries licensee, order and date; the panel says "Versions included until". HoSTage and CONspire show it as the licence's state, not as an error. |
| R1.12 | Fixed, syntax-checked only (needs a baked panel to run). Animations are held while the window is open and carry on from where they were when it closes. |
| R1.13 | Fixed, with a test that fails on the old code. |
| R1.14 | Hardened. The null dereference was already guarded; a failed prepare now takes the frame down. |
| R1.15 | Fixed, not compiled: `F_SETNOSIGPIPE` on the pipe's write end on macOS. |
| R1.16 | Fixed, with a test: both `safe_script` calls load text only. |
| R1.17 | Fixed, not compiled: callback and user data are read as one pair. A SysEx that does not fit a block is carried to the next. |
| R1.18 | Fixed. The worker test finds the root build's Panel Probe CLAP and runs on it, and prints SKIPPED when it finds none. The stem and NaN tests check what they say. |
| R1.19 | Fixed. The worker publishes the plug-in's latency in the shared header (CLAP, VST3, LV2; AU only at prepare); the proxy reads it; the service's tick asks every hosted plug-in once and calls `refreshLatency()`. Seen with a throwaway CLAP: 320 to 384 samples, reported once. |

**R2, the code read for the first time**

| # | Outcome |
| --- | --- |
| R2.1 | Fixed. The index is checked against the lane count, in `kitPad` and in its live-mute branch. Test in `LicenceWorks.cpp`: segfault without the fix, pass with it. |
| R2.2 | Fixed. `ModuleClock::advance` says when the clock jumped; Echo, Strum, Humanize and Length then send their queued note-offs and drop their queued note-ons. Tests for all four fail on the old header. |
| R2.3, R2.4 | Fixed. A change of Latch's or Length's settings releases what they hold; Chance keeps 128 bits a channel; nothing queues a note-on whose note-off has no room; a full table passes the note through. |
| R2.5 | Fixed (`txt::substring`). |
| R2.6 | Fixed: `removeScene` does `removeSetlistItem`'s bookkeeping. |
| R2.7 | Fixed: a listing that throws keeps the last good list. Whether the MIDI layer throws on a real failure is not verified. |
| R2.8 | Fixed, not compiled (`#if _WIN32`). |
| R2.9 | Fixed. `Options::commandsMayNamePaths`, off by default: the page cannot name a licence file, an artwork file or the support bundle's place. The page never did. |
| R2.10, R2.11 | Fixed. |
| R2.12 | Fixed: the picker offers WAV, AIFF and MIDI, and the error names them. |
| R2.13 | Fixed, with tests. One real send to a role at a time; a message is refused while that role is inside a SysEx. A preset scan during a bulk send now gets that error. MIDI-CI messages go another way and can still land inside one. |
| R2.14, R2.15 | Fixed, with tests. The monitor sends what is new; each entry keeps 256 bytes of hex. |
| R2.16 | Fixed: the dial is read as seven-bit two's complement, as the broker reads it. The device's fast turn was not captured. |
| R2.17 | Fixed, except: a failed drum-file import still answers no request id (the page's `DrumFileImport.svelte` would read an error packet as a result; it needs a page change first); `currentMidiPortNames` still opens a MIDI system of its own, now guarded; a scan reply is held to its slot only when the dump says which slot it is. One finding was not real (`HostService_5.cpp:677`: already cut by character). |

**From the first round's smaller findings: hangs, silent failures, wrong input**

- Worker: a prepare that fails is answered as an error; a scan timeout is quarantined on its
  second failure; the hello wait notices a dead worker (0.26 s, was 15 s); threads that miss the
  shutdown deadline end the process; CLAP's `stop_processing`, `reset` and `flush` are called as
  the audio thread; a VST3 program change is passed on; `markMissingExcept` compares keys.
- Rack: MIDI data bytes are masked to seven bits; a block that finds the MIDI output busy is
  carried, not dropped; a part on a removed output pair plays on the first; levels and pans that
  are not numbers are refused; `sendPartMidi` says when a SysEx did not fit.
- MIDI and audio: ALSA waits 200 ms at most before a read or write, so stopping cannot hang (on
  the live path: wants one real playback on Linux); WASAPI exclusive mode renders on its own
  event; a WinMM SysEx that the driver never returns is given up after 2 s. (Windows: MinGW
  syntax only.)
- Window and programs: a web view that cannot start says so (a message box on Windows, not
  compiled); ending a child program ends what it started (a process group; a job object on
  Windows, not compiled); a hung toolchain check is ended after 60 s; a save or a file request
  that fails answers; quitting with unsaved work when the page is silent asks first.
- HoSTage: tempo-sync peers are bounded (20 to 999 BPM, 64 peers); a corrupt file goes into the
  support bundle as it is, under `.raw`, when the user chose to send plug-in state, and otherwise
  as a note in its place (its size, a digest, where reading stopped; Michael's choice, 2026-12-30); the worker's windows are moved without waiting for them
  (Windows, not compiled); INFOrmant hands the page at most 2000 messages at a time.
- Device profiles: a "14bit" value is decoded as two bytes.

Left, and why: the window's saved position (maximised, mixed scaling, a monitor gone) needs
Windows to work on; a return on a removed output pair stays silent (the main pair is the wrong
place for a monitor mix); no cancel button calls the new `cancelBuild`; the plug-in probe's items
that need a Mac or a lifecycle decision (`hb7` 2, 4 to 8, 10, 12); and the maintenance items
(helpers written twice, thin tests, device I/O on the screen's thread).

**For Michael**

- Windows: `.\tools\scripts\home-checks.ps1 -Only cxx`. First to meet MSVC: `MidiClockSender.h`,
  `Process.cpp` (job object), `WebViewWin32.cpp`, `NamedPipe.cpp`, `Ctrl49PrivateInput.cpp`,
  `EditorDock.cpp`, `EditorWindows.cpp`, `WinMM.cpp`, `WasapiAudioSystem.cpp`. By hand: a
  component export from CONspire (a download), a MIDI clock output chosen and still chosen after
  a restart, a backing file with Play pressed twice, a CTRL49 Groove pad past the kit's lanes.
- Mac VM: `docs/mac-checklist.md`; new there is the download in section 7. Never compiled:
  `WebViewMac.mm`, `AudioUnit.cpp`, `CoreMidi.cpp`, the macOS branches of `NamedPipe.cpp`,
  `Vst3Host.cpp` and `Files.cpp`.
- Linux: one real playback through ALSA.

## Third round, 2026-12-30: the second round's fixes, read again

Five read-only reviews of the 3,600 lines the second round changed, each given the fixer's own
account and told to check it. No crash and no data loss was found, and the two rewrites (the
backing player, the clock sender) were found sound line by line. What was done about each is in the section after the table.
All of it is from reading, but for T7 and T12, which were tried in Python. Nothing was compiled
for MSVC or macOS.

| # | Where | What |
| --- | --- | --- |
| T1 | `core/licensing/src/LicenceStore.cpp:158` | A genuine code too old for this build, pasted over a valid licence, replaces it and clears its seats. |
| T2 | `conspire/src/Licence.cpp:45`, `hostage/src/HostService_8.cpp:3148`, `HostService_2.cpp:1126` | "News, not an error" is decided from the store's state after `install()`. With a too-old licence stored, a forged or mistyped code, or a failed write, shows no error. Two reviewers. |
| T3 | `core/perf/include/cp/NoteModules.h:1034, 505` | On a clock jump Humanize and Strum drop the player's own delayed note-ons, so a key or chord held across Play never sounds. |
| T4 | `NoteModules.h:167`, `Transport.h:173` | The jump test misfires under a host tempo outside 20 to 300 bpm, on a steep tempo ramp with large blocks, and after a zero-length block: Echo, Strum and Humanize then flush on every block. |
| T5 | `hostage/worker/Vst3Host.cpp:1318` | `kLatencyChanged` restarts the plug-in each time it is seen; a plug-in that posts it on every activation is restarted every 20 ms. The loop taken out of CLAP. |
| T6 | `Vst3Host.cpp:1329`, `ClapHost.cpp:573`, `PluginWorkerMain.cpp:1925` | A restart whose prepare fails leaves the plug-in silent and the host untold. |
| T7 | `core/scripting/src/PythonScriptEngine.cpp:8614` (`findReadRoots`) | `site-packages` lies inside the standard library's folder on an ordinary install, so installed packages are readable and their native modules load. A bundled runtime has none. |
| T8 | `PythonScriptEngine.cpp:298` | Dictionary keys that are not exactly text, a number or a boolean are dropped silently: enum members, subclasses, `None`, tuples. |
| T9 | `PythonScriptEngine.cpp:272-310` | The new `PyErr_Clear` calls can swallow the watchdog's stop. |
| T10 | `hostage/src/BackingFilePlayer.h:119` | A block the audio thread skips (the device being prepared) is taken for a jump on the next: a short drop-out. |
| T11 | `BackingFilePlayer.h:130` | A seek after a tempo change lands the stems in the wrong place; exact at one tempo. |
| T12 | `PythonScriptEngine.cpp:8569` | The temporary-folder message is set only on a plain `import tempfile`; `tempfile.gettempdir()` returns a made-up name. |
| T13 | `hostage/src/MidiClockSender.h:67, 131` | Ticks carry the audio callback's own jitter and can be 1 to 2 ms late; two callbacks back to back send a burst. |
| T14 | `core/rack/include/cr/Stages.h:325, 335` | A carried block is sent before the release that was pending, so its notes are cut; and it has no age limit. |
| T15 | `core/rack/include/cr/Midi.h:38` | The seven-bit mask is on the readers and not on `isNoteOn` and `isController`. |
| T16 | `core/rack/src/Engine.h:114`, `HostService_6.cpp:1403` | `queue()` answers false after queueing part of a list, which its caller reads as nothing sent. |
| T17 | `core/base/src/Process.cpp:147, 196, 245` | `kill()` does nothing once the first program has gone, though what it started runs on; the child keeps the terminal's input and can be stopped by it. |
| T18 | `core/deviceprofile/DeviceService.cpp:808, 1159, 1223` | A finished send still waiting for its answer stays open for ever; a scan's slot check may refuse a device that numbers slots from another base; a refused transmit leaves a scan entry half written. |
| T19 | `conspire/src/Exports.cpp:296` | A toolchain check that is ended, or unreadable, still tells the page nothing. |
| T20 | `core/window/src/mac/WebViewMac.mm:265` | The download branch runs before the address is checked. |
| T21 | lower | `HostService_8.cpp:1680` (the product build's kill hook left set if the loop throws), `IsolatedPluginProxy.cpp:536` (Windows: a refused pipe spins a core), `PluginWorkerControlChannel.h:51` (the destructor still frees the pipe unlocked), `Vst3Host.cpp:1573` (a program change on any channel moves the first program parameter), `Lv2Host.cpp:776` (a latency that keeps moving is followed every tick), `CoreMidi.cpp:75`, `Vst3Loop.cpp:93`, `Ctrl49PrivateInput.cpp:319` (not compiled), `PythonScriptEngine.cpp:8621`. |
| T22 | tests | The kit-pad test asserts nothing (`check (true, …)`); the stem test's place is checked to 49 frames; "only the waiting send is retried" passes on the old code; the worker test's skip reads as a pass and does not depend on the plug-in it loads; nothing tests the clock sender, `commandsMayNamePaths`, a key held across a jump, or a too-old code over a valid one. |

Found sound: the backing player's audio thread (no lock, allocation or I/O), its jump detection
against the real transport, the clock sender's queue and its replacement, the guard's fail-closed
path and ids, every module on a list of thirty standard-library imports, the AU's MIDI-out
seqlock, the job object and process group, `alwaysAllowed`, and that `commandsMayNamePaths`
breaks no flow the page has.

### What was done about the third round (2026-12-30)

Checked after all of it: the whole Linux build, all 66 tests, the Python engine's tests in a
build with Python on, and the web bundle. No Windows or macOS code was compiled, but for a
MinGW syntax check of `Process.cpp`.

| # | Outcome |
| --- | --- |
| T1 | Fixed. A too-old code is refused over a licence that works here, which stays with its seats. Test. |
| T2 | Fixed. `LicenceStore::install` answers with an `InstallResult` (the words, and whether the code was kept as news); the three callers no longer read the store's state to decide. Tests. |
| T3 | Fixed. On a jump Humanize and Strum start the player's own waiting notes at once (`PendingEvents::restartAt`) and end each once at key-up. Tests for both; the rhythm re-strum goes the same way and has no test of its own. |
| T4 | Fixed. The modules' clock keeps the transport's own block end and allows half a block of slack; under host sync the transport's slope follows the host's tempo unclamped. The arpeggiator has the same slack. A seek of under half a block is no longer a jump. Nothing in `CE/` calls `applyHostPosition` today, so the host path is held by its test alone. |
| T5 | Fixed. A latency notice restarts a VST3 plug-in only if the figure moved, or the last such restart was over two seconds ago. A plug-in that posts the notice at every activation: 729,307 activations before, 7 after. |
| T6 | Fixed. A restart whose prepare fails ends the worker with the code a failed block gives, so the host knows. CLAP and VST3. |
| T7 | Fixed. Nothing under a `site-packages` or `dist-packages` folder is read or loaded; in a venv the base Python's folders are asked for. Tried on Linux with 3.12 and 3.13 only. |
| T8 | Fixed. Subclasses of text and numbers (enum members), `True`, `False` and `None` are named without running the script's code; any other key is left out, and the log says so once. |
| T9 | Fixed. A walk stops on a pending error, and every bridge function hands a pending error on, so the watchdog's stop is not swallowed. The host call still runs once with the cut-short value before the script stops. |
| T10 | Fixed. A block the audio thread skipped is owed and applied at the next, with no seek. The test fails on the old header. Frames owed across a change of sample rate are not rescaled. |
| T11 | Written down in the player's header and in known issues; not changed. |
| T12 | Fixed. `tempfile.gettempdir()` and every way of making a temporary file give the same refusal. |
| T13 | Fixed. The clock hands the sender each block's length, and the sender times blocks one after another, at most a block ahead, starting again after a stall. The header says a tick can be one or two milliseconds late. Tests with a made-up port. |
| T14 | Fixed. The pending release goes first; a carried block's note-ons older than a block are dropped with their note-offs. Tests. |
| T15 | Fixed. `isNoteOn`, `isNoteOff` and `isController` read the masked bytes, in the rack and in `MidiRelease.h`. |
| T16 | Fixed. `queue()` takes a whole list or none of it. Test. |
| T17 | Fixed off Windows: `kill()` ends the group though its first program has gone (TERM, then KILL after 200 ms), and the child's input is `/dev/null`. Test. The Windows half ends the job object and is not compiled. |
| T18 | Fixed, one part in part. A finished send is open only while it is the newest to its role (test); a scan's entry is settled before the next request goes out. The slot check now learns how the device numbers its slots from the answers it takes, so a late answer to a scan's first slot is still taken; no profile we ship uses the check. |
| T19 | Fixed. A check that ends without an answer sends the page its reason, and the settings pane shows it and keeps its list. |
| T20 | Fixed, not compiled. |
| T21 | Fixed: the kill hook's guard, the pipe's ten-millisecond pause (its effect on Windows untried), the channel's destructor, a program change by channel (untried on a plug-in of several parts), a moving latency taken only after a tenth of a second at rest, `CoreMidi.cpp` and `Vst3Loop.cpp` (neither compiled), the library folder's path. |
| T22 | Fixed: the kit-pad test reads what a pad muted; the stem test holds to five frames; the bulk-send test fails on the old code; the worker test depends on the plug-in it loads and a skip shows as skipped; new tests for the clock sender, `commandsMayNamePaths`, a key held across a jump and a too-old code over a working one. Not tested: `setPluginArtwork`'s refusal. |

Left as it was: the extra note-offs Echo and Length send on a jump or a change of mode, which
no instrument should mind.
