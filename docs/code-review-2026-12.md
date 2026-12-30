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
