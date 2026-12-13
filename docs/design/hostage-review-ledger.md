# HoSTage Windows and Linux review ledger

## Preview 69 · 21 November 2026

Reviewed baseline `165839eedafe` (preview 68). Each row identifies the failure, the implementation that addresses it and the evidence to rerun when that implementation changes. Use the IDs in later reviews so a new finding can be distinguished from a regression.

| ID | Failure and behavior after the fix | Regression coverage |
| --- | --- | --- |
| R69-1 | Sample loading and kit recall could replace the buffers or voices while the graph was reading them. `OneShotSampler::publishKit` stages an immutable snapshot. The render thread adopts it at a block boundary, invalidates voices with replaced samples and leaves destruction of the previous kit to the publisher. A failed strict recall preserves the playing kit. | `testBuildDrums` alternates populated and empty kits while another thread renders. The same suite checks sample-offset playback, failed recall and missing-asset recovery. |
| R69-2 | A cold setlist change could tear down the current rack while the next song was loading. `goToSetlistItem` pins the requested capture, including with preload-ahead disabled. The active song stays in place during preparation. The switch consumes the prepared instruments and effects. A failed preparation or 15-second preparation timeout cancels the request. | `testLibrary` checks a warm switch, a delayed cold request, failed construction with the original processor still present, and retry. A graph attachment timeout withholds song cues. |
| R69-3 | Disabling or losing a MIDI input could leave a note or sustain pedal held. The player now records the physical endpoint ID and original MIDI channel in `MidiInputHolds`. Disable and device polling release notes and hold pedals when their last source disappears. | `testReliableSaveAndMidi` merges two source IDs holding the same note and pedal, unplugs one and disables the other. It also checks a note held exclusively on a different channel. |
| R69-4 | A busy plug-in could stall a named-show autosave or leave the dirty show unscheduled. `prepareShowCapture` retains the exact graph nodes. Isolated-worker state reads run on a background thread. The control thread rejects superseded captures and retries failed saves up to five times with backoff. The Shows panel displays the failure. | `testReliableSaveAndMidi` makes a worker refuse fresh state, checks the previous file, releases the worker and verifies the automatic rewrite without a new edit. Manual saves and exports retain their strict fresh-state checks. |
| R69-5 | Two HoSTage instances could overwrite the same named show. The service records a SHA-256 baseline on open or successful save. Under a per-path interprocess lock it compares the destination before atomic replacement. A conflict leaves the destination intact and allows saving the local edits under another name. | `testReliableSaveAndMidi` changes the destination between saves, verifies the external bytes and saves a recovery copy. For older session records the initial baseline is taken when the session loads. |
| R69-6 | The package workflow could pass with a blank rack window or unusable helpers. Both jobs require the embedded interface to return the native rack ID and the installed scanner and worker to render MIDI through the test VST3. The fixture is a build-only target. | `hostage-standalone.yml` exercises the package and `CEditorPluginWorkerRealVstSmoke` requires a nonzero output peak. `HOSTAGE_PACKAGE_READY_FILE` enables the interface handshake for the smoke run. |

### Verification scope

Ubuntu release verification completed on 21 November 2026.

- The full instrument-host service suite passed 2,369 checks. The separate sample-kit, practice and gig suites passed, along with the performance engine, worker bridge and data plane, and both CTRL49 screen suites.
- The web suite passed 10,167 tests with 16 skips and zero failures.
- A fresh temporary profile opened the embedded rack from the extracted preview 69 package. The packaged binaries matched the release build byte for byte. Its scanner found the fixture and its worker rendered 64 blocks at 48 kHz with a peak of 0.125 and restored its state.
- Ubuntu artifact: `hostage_0.1.4~linuxpreview69_amd64.deb`. SHA-256: `70eca552de3c7c640c7f9987dae27d51dcc262d893edb7291a821df29e168b26`.

Hardware acceptance remains open for sustained playback during kit and song changes and physical disconnect with held keys or sustain. The Windows workflow still needs execution on Windows. Explicit Save/Export and show document serialization still run on the controlling thread. Autosave moves the isolated-worker reads off that thread. The concurrent-save regression simulates an external writer by changing the file between saves.

### Repeating the software checks

From the repository root, after the native build, run these commands on Ubuntu. For Windows use the release binaries and setup sequence in the package workflow.

```bash
build/linux/CEditorInstrumentHostServiceTests "$PWD/build/linux/CEditorScannerStub"
HOSTAGE_TEST_BUILD_DRUMS=1 build/linux/CEditorInstrumentHostServiceTests "$PWD/build/linux/CEditorScannerStub"
HOSTAGE_TEST_RELIABILITY=1 build/linux/CEditorInstrumentHostServiceTests "$PWD/build/linux/CEditorScannerStub"
(cd CE/web && npm test)
```

## R70 · Player exports and Practice · 21 November 2026

These fixes follow preview 69. R70 is the review batch identifier. The Ubuntu release build passed all 2,379 instrument-host service checks, including the export and Practice regressions.

| ID | Resolution | Regression evidence |
| --- | --- | --- |
| R70-1 | Before copying, the exporter atomically creates its destination directory. A competing export takes the next numbered folder. Rollback deletes only the directory reserved by that job. Both Player and Product report the actual path, which Product also passes to Inno Setup. | `testPlayerCreator` executes the same plan concurrently, verifies two complete exports, checks the export layout when a file occupies the proposed path, then fails a stale plan and checks that both completed folders survive. |
| R70-2 | The Linux WebKit loader opens the WebKitGTK 4.1, JavaScriptCore, Soup, GTK and GLib libraries by their versioned runtime names. An exported player can start directly from its own folder on Ubuntu with the runtime packages installed. | Exported a standalone with a show, moved the export, then launched its executable in Xvfb with a fresh profile, no launcher library path and the unversioned development names blocked. The embedded rack acknowledged its native performance ID. Repeat this check on changes to the Linux browser loader or export layout. |
| R70-3 | Setting Practice Rig level to zero sends releases for its sounding notes. Raising the level again restores notes whose scheduled duration still includes the current playback position. | `testPractice` checks note-on, immediate note-off at zero, note-on at unmute and note-off at the original end. |
| R70-4 | Playback started inside a sustained Rig note plays its remaining duration. The Practice score still asks for attacks beginning in the selected range. A count-in delays carried notes until the downbeat. | `testPractice` checks a bass note across bar two, the next expected key, another loop iteration and a mapping change during count-in. |
| R70-5 | MusicXML directions use a finite positive playback tempo when supplied and otherwise use the written metronome marking. Both paths apply the direction's offset. | `testPractice` checks a written 84 BPM alongside dynamics, zero playback tempo and a valid 110 BPM override. |

### Separate Windows feature · R70-6 · Open

Windows Listen currently supports another stereo output pair on the main interface. Selecting a second independent Windows device for headphones needs a Windows backend for device selection, clock differences and disconnect handling. Keep this as feature work. Acceptance should include the M-Track for Main and the SteelSeries for Listen. Windows execution and physical acceptance remain pending.

## R71 · MIDI releases, preset auditions, tuning, markers and recovery

The IDs match the 11 findings from the Windows and Linux review. Ubuntu automated checks exercise the shared code. Windows execution and physical acceptance remain pending.

| ID | Resolution | Regression evidence |
| --- | --- | --- |
| R71-5 | The MIDI insert rack records pitches and channels at its final output. A structural edit releases those notes ahead of new attacks and replaces intermediate mappings. Parameter edits on the same route retain the modules. | With +12 and +7 inserts, key 60 sounds 79. Removing the first insert sends a single release for 79. |
| R71-1 | Backing playback releases active hold controllers at region boundaries and on cleanup. | A trimmed region sends the missing pedal-up at sample 500 for each of CC64, CC66 and CC69. |
| R71-3 | A left trim reconstructs keys already released under sustain. It sends their attacks and releases under the restored pedal. | The fixture checks pedal-down, attack, key release and the original later pedal-up in order. |
| R71-6 | Live preset auditions advance on the audio sample clock. Replacing or stopping the phrase releases its outstanding notes. | At 1 kHz, the attack at 20 ms and release at 420 ms land in blocks one and four. Cancelling during the hold emits a release. |
| R71-11 | Recent-play phrase extraction counts overlapping strikes per input channel and pitch. | Two strikes, one recorded release and the cut at the end of the phrase produce two releases. |
| R71-7 | The MPE transformer releases the output voices of the input channel receiving All Notes Off or All Sound Off and removes their expression mappings. | A note remapped from channel 1 to 2 gets a member-channel release. The next input gesture produces no stale pressure. |
| R71-10 | Highest and average pressure are recalculated when a finger lifts. | For both modes, releasing the 100-pressure finger leaves 30 on the remaining finger, then zero after its release. |
| R71-9 | The part filter routes polyphonic aftertouch through the note mapping established at the attack. | Key 60 still sends pressure to sounding pitch 72 after a transpose edit. |
| R71-2 | Reset 12-TET sends an equal-tempered table to previously tuned part destinations using their MIDI device IDs and tuning programs. A failed delivery reports the part or previous hardware output. | The stub receives all 128 equal-tempered pitches on device 12, program 3, even after the part opts out. |
| R71-4 | Marker export resolves the selected song's saved rack, including its meter and section scenes. A missing or unreadable saved rack produces an error. | A saved 6/8 song retains its 150 BPM section and second marker at tick 2880 after the open rack changes to 4/4 and 190 BPM. |
| R71-8 | Recovery and active plug-in load markers carry operation IDs. Each completion removes its own entry and preserves other outstanding work. Startup can read the existing marker format. | An effect begins and finishes while an instrument load remains outstanding. Recovery still identifies the instrument on restart. |

The MIDI component cases are in `testHeldNoteBoundaries` in `PerformanceEngineTests.cpp`. The service suite covers tuning delivery, marker-file contents and overlapping recovery operations. Ubuntu release verification passed 607 performance-engine checks, 31 part-filter checks and 2,382 instrument-host service checks.

The web suite passed 10,167 tests with 16 skips. The single Ubuntu installer is `hostage_0.1.4~linuxpreview71_amd64.deb`, SHA-256 `f1f31c0152c80400499ee240e28b68242d369a33e1ab13732f612f95aa6a6e24`. The extracted package matched the release binaries. Its scanner and worker rendered 64 blocks at 48 kHz, reached a peak of 0.125 and restored plug-in state. The embedded rack confirmed its native performance ID on a virtual display with a fresh profile. The GUI check redirected the single-instance lock to a temporary file so the installed HoSTage session could remain open.

## R72 · Song tails, Line Check, loopback calibration and insert measurements

This review covers the shared Windows/Linux implementations outside R69–R71. R72 is a source review and local Ubuntu build. Preview 71 remains the packaged release.

| ID | Finding and fix | Evidence |
| --- | --- | --- |
| R72-1 | During a song change, the outgoing instrument accepted sustain release but discarded sostenuto and Hold 2 releases. It now forwards the shared set of MIDI release events and clears all three hold pedals when retiring generated notes. | The real rack graph with two stub synths checks that CC66-up and CC69-up reach the outgoing synth after the replacement. |
| R72-2 | Input metering assumed that a callback buffer index was a physical interface channel. The probe now translates packed inputs through the active-channel mask supplied at device start. | With only physical inputs 5–6 enabled, a signal in the second callback buffer registers on input 6 and selects stereo pair 5–6. |
| R72-3 | Line Check deduplicated by kind and display name, hiding distinct routes with the same label. Deduplication now includes the physical range, port ID and mapping status. | Two identical rows collapse to one entry while a second physical range with the same name remains visible. |
| R72-4 | A remembered MIDI output could still count as mapped or passed after disconnection. Line Check compares resolved IDs with current outputs at startup and periodically during the session. Reconnection returns the row to Pending. | A simulated MIDI disconnect clears a passed result and reconnecting requires a fresh signal. |
| R72-5 | Loopback calibration stored its result under the device setup restored after the probe. It now captures the driver, input/output names, rate and block size while measuring, saves under that key and checks the current key before displaying a reading. | Verified the setup-key paths by inspection. The existing simulated cable tests cover 7, 64 and 1,733 sample delays. Driver renegotiation remains a physical acceptance item. |
| R72-6 | A slow UI poll could fill the effect's four-second graph with copies of the latest reading. Each stream now records up to 40 actual level windows. A callback can span several windows. | A single callback containing loud, quieter and silent windows produces distinct values without intermediate UI reads. |
| R72-7 | An effect tail could begin and end between UI polls, or continue to be labelled as ringing after it ended. Tail duration and active status now follow paired input/output windows on the audio clock. | The synthetic effect leaves a 100 ms tail. A single late read reports that duration and shows the current silence. |
| R72-8 | Repreparing an effect could display levels, spectrum and tail history from the old audio stream. Prepare now invalidates the published measurement and resets capture and history. | A sample-rate change after a completed measurement yields an empty reading until fresh samples arrive. |

Regression entry points are `testSongTail` and `testSmoothEffectBypass` in `RackHostTests.cpp`, and `testLineCheck`, `testInputSignalLearning` and `testLiveInputPart` in `InstrumentHostServiceTests.cpp`.

The Ubuntu release build linked HoSTage successfully. All 298 rack-host checks and 2,386 instrument-host service checks passed. Windows execution and physical acceptance remain pending.

## R73 · Preset sound analysis and audition previews

Scope covers the shared Windows and Linux measurement, cached audition audio and scanner-worker protocol. The review did not change the audio path used to play a live rack. Existing profiles and previews acquire the new measurements when reanalysed.

| ID | Finding and fix | Evidence |
| --- | --- | --- |
| R73-1 | Stereo channels with opposing polarity cancelled in the spectrum measurement. The analyser now combines the energy from each channel. | Opposite-polarity tone regression. |
| R73-2 | A drum or pluck ending before the sustain window could get an empty spectrum. The analyser falls back to the loudest window and can analyse clips shorter than one FFT frame. | Short percussion-style tone with a silent sustain window. |
| R73-3 | Short key holds could put the velocity and release-reference measurements outside the held portion. Both windows now respect the recorded key release. | Short key hold followed by a louder release. |
| R73-4 | The envelope drawing could omit the last samples when the render length was uneven. Its buckets now cover the complete clip. | Peak at the last sample. |
| R73-5 | Stereo cancellation could produce an inaudible audition clip. When the mono average loses over 20 dB against the strongest channel, the preview uses that channel. | Opposite-polarity snapshot written and decoded. |
| R73-6 | Concurrent cache writers could share a temporary file and delete the existing preview before replacement. Each writer now publishes a uniquely named file with a same-directory rename. | Simultaneous writers to the same key. |
| R73-7 | Cache conversion accepted unusable sample rates and reads assumed all entries had the expected format. Conversion now checks the input rate and output length, bounds interpolation, and treats incompatible or unreadable entries as cache misses. | Nonfinite input rate preserves the previous preview. Read checks reviewed in source. |
| R73-8 | A newly silent measurement left the old audible clip available. The worker now removes it. | An audible snapshot followed by a silent measurement of the same preset. |
| R73-9 | Worker jobs dropped custom settling options and accepted render settings that could never advance. Job XML now preserves settling values, handles older documents and checks the render settings. | Job round trip with custom settings and a zero-block rejection. |
| R73-10 | Invalid program locators could select slot zero. Rack loading, comparisons and analysis now use the same checked integer parser. | Malformed slot rejected in the audition path. |
| R73-11 | Concurrent analysis launches could choose the same job filename. Each launch now gets a UUID and checks its job write before starting the worker. | Coordinator job creation and cleanup inspected. |
| R73-12 | Pipe reads could split a UTF-8 character. The coordinator now assembles a complete line before decoding it. | Stub emits the two bytes of an accented character separately. |
| R73-13 | Diagnostic chatter could keep a stalled job alive. The JUCE pipe readers on both platforms could also hold back short reports while waiting for a full buffer. The watchdog now follows protocol events on a monotonic clock and the coordinator consumes flushed messages promptly. | Stub announces a preset, then repeatedly prints diagnostics without producing a finding. |
| R73-14 | An early DONE could imply success with presets missing. The coordinator now reports the incomplete batch and retains findings already received. | Two requested presets, one finding, then DONE. |

Regression suites are CEditorInstrumentHostServiceTests and CEditorSonicAnalysisWorkerTests, each invoked with CEditorScannerStub as its argument. Windows execution and physical acceptance are pending.

Ubuntu release verification rebuilt HoSTage and the plug-in scanner. All 2,395 instrument-host service checks and 49 analysis-worker checks passed. This round produced no installer.

## R74 · Setlist Soundcheck reference checks and CTRL49 reporting

Reviewed the song-by-song reference pass used before a show, including inherited rack captures, dependencies used by later song sections, MIDI output resolution and failed measurement reporting. This pass checks file presence and routing references. Audibility, file decodability and successful port opening require other checks.

| ID | Finding and fix | Regression evidence |
| --- | --- | --- |
| R74-1 | An available hardware instrument could be flagged as disconnected because Soundcheck compared its saved physical ID directly with JUCE's device list. The check now uses the host's output list, the logical connection for the current interface, and the unique-name fallback used on recall. | Changed ID resolves by unique name. Duplicate names are ambiguous and an exact mapped ID resolves them. |
| R74-2 | Song and scene MIDI cues could point at missing outputs without a warning. Soundcheck and cue delivery now share port resolution. Song cues are checked even when the rack capture is missing. | Missing song and section-scene cue ports are reported. |
| R74-3 | Only the opening scene was checked. Each distinct scene referenced by the song's sections now receives the same reference checks as the opening scene. | Missing later scene, then a valid later scene with a missing focus part. |
| R74-4 | A song could pass with its backing file missing. Soundcheck now uses the playback file lookup, including built-in media, independently of the rig check. | A missing guide track is reported alongside a missing rack capture. |
| R74-5 | An existing MIDI backing assignment could point to a removed rack part without a warning. Soundcheck checks assigned destinations of named tracks against the song's rig. | A named piano track references a removed part. |
| R74-6 | A part send or an auxiliary instrument output could point at a missing return or destination bus. These references are now checked alongside the main part route. | Separate missing part return, extra-output return and extra-output bus. |
| R74-7 | A missing ducking source passed the check. Soundcheck now reports the absent source part. | A part references a removed sidechain source. |
| R74-8 | A missing rack capture could display the previous song's rig as the basis for its check. Its row and following songs that inherit that rig now identify the unresolved capture. | An opening rig, a missing capture and a following inherited song. |
| R74-9 | After a failed repeat measurement the CTRL49 could show the old successful reading without the new error. The failed attempt now appears first in the problems list and the earlier usable reading is retained. The browser stand-in uses the same ordering. | Measure a real graph, repeat with zero callbacks, then inspect the surface song. The web test checks the displayed status and error line. |

Regression entry points are testSetlistSoundcheck in CEditorInstrumentHostServiceTests and CE/web/test/ctrl49StagePages.test.js. Windows execution and physical controller, audio and MIDI port checks are pending.

Ubuntu verification rebuilt the embedded web UI and the HoSTage release executable. All 2,405 instrument-host service checks and all 35 web checks across the CTRL49 stage pages, Soundcheck and setlist layout suites passed. No installer was created or installed.

## R75 · Gig History snapshot comparisons

Reviewed Shows → Gig history, from reading an archived manifest and capturing the playing rack through the comparison shown in Shows. Export with backing media was included in regression verification. This review does not change the gig archive format.

| ID | Finding and fix | Regression evidence |
| --- | --- | --- |
| R75-1 | Compare could fall back to cached plug-in state and report a match while a worker was busy. It now requires fresh state, as Capture does, and surfaces the worker's error. | A successful comparison followed by a busy worker refuses the second comparison. |
| R75-2 | Checking only the format label allowed newer archives or an unreadable rack to produce misleading differences. Compare checks the supported version and uses the rack reader before capturing the current rig. | A newer version and a manifest with the rack missing both produce errors. |
| R75-3 | An earlier match or list of changes could remain visible after a tracked edit or a failed repeat comparison. Both now invalidate the displayed result. | Edit a song after an exact match. Repeat a comparison with a busy worker or a damaged archive and check the state returned to Shows. |
| R75-4 | Rack properties present only in the archive were skipped, and removed part or song fields could give a bare “changed” label. The comparison now walks the properties from both versions and names removals. | A removed rack field and a removed part field are both reported by name. |
| R75-5 | Reordering existing parts or songs in the same edit as an addition or removal hid the reorder. Compare now checks the relative order of the IDs that remain. | Reverse two retained parts and add a third. Both changes appear. |
| R75-6 | JSON object property order alone could register as a change. Object fields now compare by name recursively. Ordered arrays still compare positionally. | Reordered properties within an object inside an array compare equal. |
| R75-7 | The same carried library records in a different traversal order could report a library change. Compare now matches records by record ID, reports individual record changes and still checks the other library properties. | Reverse the order of the same two carried records and check that no library difference appears. |
| R75-8 | Two instances of the same instrument could produce indistinguishable part labels. Duplicate part and song names now include their position in the relevant rack or setlist. Duplicate library names include the record ID. | Muting only the second TyrellN6 identifies Part 2. |
| R75-9 | The session settings file repeatedly serialized the entire gig list and comparison even though neither was restored from it. These transient fields now stay in the Shows UI payload. | The gig remains listed, while a subsequent show-state write omits the unused fields. |

Regression entry points are testShows, testReliableSaveAndMidi and testSongBackingFiles in InstrumentHostServiceTests.cpp. Windows execution and physical acceptance remain pending.

Ubuntu verification rebuilt the release standalone. All 2,415 checks in the instrument-host service suite passed. The focused backing-media run also passed all 18 checks, including importing an exported gig into a fresh profile with its backing file. No installer was built or installed.

## R76 · Beatbox to Drums capture, training and take review

Reviewed the path from a live input transient through four-hit microphone training, classification, correction and saving a new drum pattern. The release build uses the same capture and classifier code on Windows and Linux. Regression fixtures supply audio samples and advance the transport in software.

| ID | Finding and fix | Regression evidence |
| --- | --- | --- |
| R76-1 | The detector read only the left input. A right-only mic on a stereo pair now triggers detection, and analysis stays on the channel selected at the onset for the duration of the hit. | A right-channel pulse with silent left produces a hit with the expected peak. |
| R76-2 | A queued hit or an unfinished analysis window could cross a quick stop and restart. Each arming now identifies its own queue entries and resets the audio thread's detector state. | Queue a full hit and half of another, then immediately restart without an intervening audio callback. Neither is delivered to the new session. |
| R76-3 | A nonfinite input sample could create a spurious onset or contaminate the features used for training. The detector treats it as silence on the affected channel. | Inject NaN, then a valid hit and check the reported peak and feature. |
| R76-4 | A refused Train or Record request could stop the active session and clear its hits before validation. A replacement session is now committed only after its input, pattern, training and transport checks pass. | Request recording with the transport stopped after the first teaching hit, then complete the remaining three examples. |
| R76-5 | Starting to retrain a drum destroyed its working four-example set. The replacement is now staged until all four hits arrive. Completed training remains usable in the session when writing to disk fails. | Cancel after one replacement hit and record with the original profile. |
| R76-6 | Reusing the same rack part after changing its microphone route could select the old training or save new examples against the wrong input. Arming resolves the profile from the current endpoint and drum notes. Changing the input during teaching cancels that session. The dock's training count is also scoped to the selected mic. | Switch channels on one part, switch back and record, then change channels while teaching. |
| R76-7 | A malformed saved example could be coerced into a usable-looking drum class. Loading now requires four complete examples of four finite numeric features. | Replace one feature with a string and verify recording refuses the incomplete class. |
| R76-8 | Two exact matches at zero distance were labelled confident. Equal scores now flag the hit as uncertain in Review. | Give two drums identical profiles and classify a matching pulse. |
| R76-9 | Keep could save a partial take while recording or act on a different pattern. Cancel could also affect a different pattern. Keep now requires the owning pattern and Review state, and refuses to create an empty pattern when all hit destinations have disappeared. | Try Keep during recording and from another pattern, keep the reviewed take, and try Cancel from another pattern during teaching. |
| R76-10 | The CTRL49 beatbox recording length inherited the Groove page's bar setting and had no dedicated adjustment. Encoder 3 now sets one to four bars on BEATBOX, independently of Groove; the default is one bar. | Change the length through encoder 3, change the Groove length, and read the BEATBOX labels again. |

Regression entry point is testBeatboxCapture in the focused HOSTAGE_TEST_BUILD_DRUMS service suite. Microphone acoustics, physical controller interaction, device latency and Windows execution remain pending.

Ubuntu verification rebuilt the embedded web interface and release standalone. All 2,415 checks in the full instrument-host service run, all 53 checks in the focused drum run and all 36 checks in the hostProductBuild web test file passed. No installer was built or installed.

## R77 · Live-input tuner and audio looper

Reviewed the Live Input Tools controls, tuner detection and muting, and the recording, overdub, playback and meter-poll paths of the session audio looper. R71 covered MIDI tuning messages; R76 covered beatbox hit training. This pass concerns pitch detection and looping of incoming audio.

| ID | Finding and fix | Regression evidence |
| --- | --- | --- |
| R77-1 | Low notes could produce a high-pitched reading because the first correlation value tested was treated as a peak without a measured left neighbour. A pitch now requires a local maximum with measured neighbours on both sides. | A synthetic 41.2 Hz bass E is detected within 0.5 Hz. The existing A4 regression also passes. |
| R77-2 | The tuner ignored the right side of a stereo input. It now measures both channels and analyses the one with the most energy after removing its constant offset. | A2 on the right channel with silence on the left. |
| R77-3 | DC offset could dominate pitch detection. The analyser now removes the window mean before estimating pitch, and constant input yields no note. | A right-channel tone with a DC offset seven times its amplitude, followed by a constant input. |
| R77-4 | A reopened tuner could show the previous frequency or combine partial windows from different tuning sessions. Capture windows, readouts and the sampling rate used for each window now belong to the same tuning session. | Reopen immediately after A4 and reopen after capturing only half a window. Neither displays an old reading. |
| R77-5 | Audio preparation switched off an active tuner, which could unexpectedly unmute the input. Preparation now refreshes detection and retains the user's mute until tuning ends. | Change 48 kHz to 44.1 kHz while tuning and check both the state and silent output. |
| R77-6 | Repreparing the same processor at the same sample rate erased the session loop. Compatible preparation now preserves the loop and its position. Changing sample rate still clears audio recorded at the old rate. | Replay the recorded and overdubbed signal after same-rate preparation, then verify a rate change resets it. |
| R77-7 | A loop recorded through a mono buffer could leave its other channel unwritten. Recording and overdub now feed mono input to both stored channels. | Record and overdub in mono, then verify both stereo playback samples. |
| R77-8 | Polling loop status took the audio lock. If the callback overlapped the poll it skipped loop processing. The callback now publishes mode and duration together for a lock-free status read on Windows and Linux targets. | Poll from another thread during 10,000 loop playback blocks and check the output in each block. |
| R77-9 | A second Record command during recording could replace the beginning of the take before the UI disabled the button. Repeated Record is ignored while recording. | Send Record again after the first buffer, verify its duration, and overdub the original sample. |
| R77-10 | Stop and Clear were disabled until the first audio samples arrived. The controls now allow an armed recording to be cancelled at zero duration. | Render the real Svelte controls for empty and recording states with zero samples and check which buttons are enabled. |

Regression entry points are CEditorRackHostTests, CEditorInstrumentHostServiceTests and CE/web/test/liveInputTools.test.js. Windows execution and physical interface/instrument testing remain pending.

Ubuntu verification rebuilt the embedded UI and release standalone. All 309 rack-host checks, 2,415 instrument-host service checks and the focused Svelte control test passed. No installer was created or installed.

## R78 · Mixer and CTRL49 Feedback Finder

Reviewed the shared stereo analysis tap, sustained-frequency detection, and the link between a suggestion and the Main or monitor output where Apply operates. The tests use generated audio in memory. The analysis remains observational until the user applies a notch.

| ID | Finding and fix | Regression evidence |
| --- | --- | --- |
| R78-1 | Audio after the end of an FFT window was discarded, including entire windows when a callback was large. Capture now carries partial windows across callbacks and publishes each completed one. | A single callback spanning five windows and a separate sequence of 640-sample callbacks both qualify a 997 Hz ring. |
| R78-2 | While the UI was busy, the tap retained the oldest window and ignored newer audio. A bounded queue now retains the latest eight complete windows; polling consumes them in order. | Qualify a ring, pause polling and feed enough silence to displace the tone. The next poll clears the suggestion. |
| R78-3 | Audio separated by a missed block or window could contribute to the same evidence of a sustained tone. A missed callback resets partial capture; a sequence gap restarts qualification. | Take four windows at 48 kHz, skip one, then deliver another. The two short observations do not qualify. |
| R78-4 | Poll time was used as the time the audio was heard. Buffered old audio could be treated as fresh. Window timestamps now come from capture, including the position of each window within the callback. | Processing queued tone windows with a delayed poll yields no candidate. |
| R78-5 | Preparing the audio stream cleared the tap but left the previous candidate in the analyser. Each new capture generation invalidates that reading on the next poll, including the poll before Apply. | Prepare an active tap after qualification and poll before any new samples arrive. |
| R78-6 | A slowly sliding tone could pass the stability test by staying close to its previous window while moving far from its starting frequency. The analyser now checks stability against a fixed reference for the qualification interval. | A tone stepping 12 Hz per window from 1 kHz does not qualify. |
| R78-7 | Search-boundary bin selection and clamping could exclude a valid low-edge ring or turn out-of-band spectral leakage into an edge suggestion. The search includes the nearest boundary bins, checks for a local peak, and validates the interpolated result. | A 55 Hz tone at 44.1 kHz qualifies; an above-band tone at 48 kHz does not. |
| R78-8 | At a low device rate the analyser could suggest a frequency above the notch filter's usable limit. Detection, rack application and filter configuration now share the same frequency limits. | 7.9 kHz at a 16 kHz sample rate is rejected. |
| R78-9 | Moving a monitor between two valid output pairs retained its identity and could leave Apply using the previous output's reading. An active finder now tracks the physical pair and closes if it changes. | Move a ringing monitor from the second pair to the third and attempt to apply the old reading before the next UI tick. No notch is applied. |

Regression entry point is testFeedbackFinder in CEditorInstrumentHostServiceTests (also selectable with HOSTAGE_TEST_FEEDBACK=1). The existing rack-graph test checks the 12 dB cut on the selected monitor, unaffected Main and restoration after removing the notch. Windows execution and physical feedback testing remain pending.

Ubuntu release verification rebuilt the standalone. All 2,428 instrument-host service checks and all 309 rack-host checks passed. The 20 Feedback Finder checks also passed in isolation and are included in the service total. No installer was built or installed.

## R79 · Hardware fader pickup, MIDI ordering and gesture recording

Reviewed the shared Windows and Linux Mackie/CTRL49 input path from the incoming pitch-wheel message to the active Surface assignment, parameter write and gesture recorder. A fader has acquired pickup when it has reached the current parameter position and can start changing it.

| ID | Finding and fix | Regression evidence |
| --- | --- | --- |
| R79-1 | A later fader movement could be merged with an earlier one across a strip button or transport command. Only consecutive movements of the same fader on the same endpoint now share a sweep. | Queue F1, a red button and F1 before one drain. The original page receives the first value. |
| R79-2 | The service selected the destination page once per drain. A button could switch pages and the next event would still drive the old page. Each queued event now resolves the current page when dispatched. | The same red-button callback selects an empty page. The later movement leaves the first page’s cutoff at the pre-button value. |
| R79-3 | Pickup belonged to a logical slot, so moving the physical fader on another page could leave the previous slot acquired. Pickup now tracks the last destination used by each physical fader and clears when an unassigned or dedicated page handles its movement. | Move F1 on an empty page and in a dedicated-page callback, return to the assigned page and verify that movement far from cutoff leaves it alone. |
| R79-4 | Two Mackie ports could contribute to a single sweep or inherit each other's pickup. Queue entries and fader pickup now carry the originating endpoint ID, falling back to the port name for callers without an ID. | Queue movements from two Mackie endpoints with identical display names. The second desk must reach the target before it can change it. |
| R79-5 | Reassigning or inverting a slot could preserve pickup when the new mapping happened to have the same position. Pickup checks the part, plug-in, parameter, range, inversion and step count. Rack replacement and changing Mackie mode also clear physical pickup. | Invert a slot with the target at its midpoint, then move F1 far away. Cutoff stays at the midpoint. |
| R79-6 | A slot with identical range endpoints could wait for an arbitrary physical endpoint before writing its only possible value. The first movement now applies the fixed value. | Give F1 a fixed 20% range and move it at 90% travel. |
| R79-7 | A stepped control could sound one value while its gesture recorded the unsnapped fader position. Surface, learned MIDI and on-screen slot writes now feed the mapped value used for the parameter write to the gesture recorder. | Capture a three-position fader at 68% travel and inspect the recorded automation step for 50%. |
| R79-8 | Concurrent service test processes reused the same temporary show directory. Each run now owns a unique temporary directory, shared only among its own test cases and cleaned on exit. | Run two copies of the show-save reliability suite concurrently. |

Regression entry points are `testMackieSection` and `testPerformanceSystem` in CEditorInstrumentHostServiceTests.

Ubuntu verification rebuilt the release standalone. All 2,435 instrument-host service checks and 309 rack-host checks passed. Two concurrent runs of the 13 show-save reliability checks also passed. Windows execution and physical controller testing are pending. No installer was built or installed.

## R80 · Transport commands and incoming MIDI clock

Reviewed the shared performance transport's local command queue, DAW playhead ownership, incoming MIDI transport messages, pulse timing and clock-loss detection. Regression entry points are `testTransport` and `testExternalClock` in CEditorPerformanceEngineTests.

| ID | Finding and fix | Regression evidence |
| --- | --- | --- |
| R80-1 | Separate flags for Start, Continue and Stop allowed an earlier Play to defeat a later Stop, or an earlier Continue to suppress a later Start's rewind. The last local playback command before the callback now determines the action and the pending status. | Queue Play then Stop and check pending and applied state. Queue Continue then Start at quarter note 9 and check playback begins at zero. |
| R80-2 | Restarting during playback rewound the position without telling the scheduler to release held notes. A rolling rewind now sets the jump flag for both local and MIDI Start. | Restart an already rolling transport from each source and check the jump consumed by the scheduler. |
| R80-3 | MIDI Start and Stop in the same callback could publish a start edge on a stopped block. Transient MIDI flags are consumed once and Start is reported only if playback is active at the block boundary. | Feed both messages before advancing. Check for Stop with no Start. |
| R80-4 | Incoming tempo measurement ignored sample offsets. Two pulses in one callback could measure as zero samples apart. The interval and timeout now use the actual pulse offsets within and across callbacks. | Feed successive pairs of pulses in large buffers at 48 kHz and check the resulting tempo. |
| R80-5 | The estimator rejected exactly 20 and 300 BPM, although both are valid transport settings. Its accepted interval now includes both endpoints. | Start the estimate at 120 BPM and verify convergence at 20, 200 and 300. |
| R80-6 | An external Start or Continue with no first pulse could stay in playback indefinitely. Clock-loss detection now also times out while waiting for the first pulse. | Continue 100 samples into a 48 kHz buffer. Playback is still active exactly 500 ms later and stops on the next sample. |
| R80-7 | The receiver ignored Song Position Pointer, so Continue could start at the wrong place after a hardware sequencer located within a song. The receiver converts sixteenth notes to quarter notes and signals the jump. | Send position 37 followed by Continue. Playback resumes at 9.25 quarter notes. |
| R80-8 | A local seek, incoming MIDI transport or the MIDI timeout could interfere with an active DAW playhead. While the DAW supplies position, the transport discards the local seek and ignores incoming MIDI clock and transport. | Supply a rolling DAW position of 12.5, issue a local seek, MIDI Start, locate, Continue and Stop, then advance a full second. Check DAW position, playback and clock-loss state. |

Ubuntu verification rebuilt the release standalone. All 618 performance-engine, 2,435 instrument-host service and 309 rack-host checks passed. The MIDI clock tests inject timestamped buffers and check the transport. Physical clock-source timing, per-note scheduler timing against external pulses and Windows runtime verification remain separate coverage. No installer was built or installed.

## R81 · Practice score import, count-in and scoring, and MIDI backing trim

R70 covered Practice routing and tempo precedence. This pass follows the score's written timing through file import, count-in, scoring, and reconstruction of MIDI state at a backing-file trim. IDs below are distinct failure cases, including cases that share an implementation. Regression fixtures live in `testPractice` (service suite) and the MIDI release/trim tests in the performance-engine suite.

| ID | Finding and correction |
| --- | --- |
| R81-01 | Decimal MusicXML divisions were truncated. Import now uses the actual positive divisor. |
| R81-02 | Decimal note, forward and backup durations were truncated before conversion. Cursor and note lengths now retain fractional divisions. |
| R81-03 | Fractional direction offsets placed tempo changes at the wrong beat. The tempo map retains the fractional offset. |
| R81-04 | An additive numerator such as 3+2 was read as 3. The importer sums the groups. |
| R81-05 | A mixed signature such as 5/8 plus 1/4 lost every component after the first. Each beats/beat-type pair contributes to the measure. |
| R81-06 | Words in a direction could hide a metronome in a subsequent direction-type sibling. Each sibling is checked. |
| R81-07 | Written tempo units beyond whole through 32nd were ignored. The supported metronome units now span maxima through 1024th. |
| R81-08 | Two or more augmentation dots were interpreted as one. Each dot adds half the previous increment. |
| R81-09 | A movement title without a work title fell back to the filename, including after timewise conversion. The movement title is now retained. |
| R81-10 | Silent cue notes became playable Practice notes. They now consume their written duration without creating a scored or sounding attack. |
| R81-11 | Named voices collapsed to integer zero and could break each other's ties. Ties keep the written voice identity. |
| R81-12 | A backward repeat specifying one play was forced to play twice. A single pass is now honored. |
| R81-13 | Explicit per-note dynamics were discarded. Written dynamics now scale the imported attack velocity. |
| R81-14 | Invalid multi-character pitch steps could match a substring of CDEFGAB and produce a phantom note. A pitch step must be a single valid letter. |
| R81-15 | Unknown SMPTE frame-rate codes could silently produce an invented timeline. Only the four MIDI timecode frame rates are accepted. |
| R81-16 | MIDI playback duration ended at the last key release. The file's trailing silence now extends playback to its end timestamp. |
| R81-17 | A timed, silent format-2 pattern was skipped, moving later patterns earlier. It now advances the song timeline. |
| R81-18 | Format-2 patterns each enforced a bar limit but the assembled song did not. The combined bar count is checked before appending. |
| R81-19 | Extending a tied note could leave the song end before its release when another part supplied the bar grid. Extending the tie now extends the score end. |
| R81-20 | A sound element's own offset was ignored when its parent direction also supplied an offset. The explicit sound offset takes precedence for playback tempo. |
| R81-21 | Trimming after All Sound Off could revive a killed note with a later file note-off. The held-key state now clears at All Sound Off. |
| R81-22 | Trimming after All Notes Off could revive released keys or lose their damper-held tails. That event now releases keys according to the current damper state. |
| R81-23 | A held key without a later explicit note-off was omitted when starting inside a backing track. Trim now reconstructs keys still down and the player releases them at the boundary. |
| R81-24 | Trim could replay a historical All Notes Off or All Sound Off against other live notes on the receiving channel. These historical commands now affect reconstruction only. |
| R81-25 | Channel pressure at the trim position was discarded. The latest pressure after a controller reset is restored. |
| R81-26 | If the backing selection lock was busy when a part was disabled, its note releases could be delayed. The audio callback now releases its tracked notes on that path. |
| R81-27 | A live options edit during count-in restarted the click phase. The count-in now retains its original start independently of the playback clock anchor. |
| R81-28 | Only the first of two count-in bars had an accented downbeat. The accent now repeats on each bar. |
| R81-29 | A tempo change inside the first quarter note distorted the pre-roll speed. Count-in takes the tempo at the starting beat. |
| R81-30 | Counting into a short final MIDI measure used the duration of its remaining notes to set the bar length. Count-in uses the meter or the known final bar boundary. |
| R81-31 | A routing edit just after an expected note erased the remaining late-hit window. Schedule refresh retains pending attacks and their grading eligibility. |
| R81-32 | A delayed update plotted missed notes at the poll time, sometimes stacking several misses at the end of the chart. Each marker uses its expected onset. |
| R81-33 | MusicXML notes always used channel 1. The importer resolves the part's default or the note's named MIDI instrument and retains its channel. |
| R81-34 | Unpitched XML percussion was dropped even with a declared MIDI key. Mapped hits now import on a separate drum track with their declared channel and zero-based MIDI key. |
| R81-35 | Count-in treated every beat as a quarter note and rounded fractional measure lengths. Imported bars carry their written pulse unit, including the common subdivision for mixed signatures. |
| R81-36 | A pickup measure could reduce the count-in to the pickup's duration. A written meter now supplies the full pre-roll pulse count independently of the pickup's length. |
| R81-37 | A nested repeat overwrote the outer repeat start. A stack now tracks each active repeat and its pass. |
| R81-38 | Repeating a passage could carry its ending tempo back to its beginning. A backward repeat restores the tempo at the original entry beat unless that beat has an explicit marking. |
| R81-39 | Backing trim discarded single-byte bank selection when restoring a program. The supplied MSB or LSB now precedes its program change. |
| R81-40 | A bank selected after the last program change could be applied to the current program prematurely at trim. Active and pending banks are reconstructed separately. |
| R81-41 | Bank selection on a channel without a previous program change vanished at trim. The pending bank now reaches the instrument for its next program change. |

Regression fixtures include fractional mixed-meter timewise XML, named same-pitch voices, written percussion, nested repeats, format-2 rests, live mapping edits, count-in accents and MIDI trim with channel kills, damper, pressure, open keys and bank changes. The contention branch in R81-26 was reviewed in source. Software-injected MIDI verifies the ordinary release path.

Ubuntu release verification for R81 rebuilt the standalone. Fixtures exercised both normal file loading and direct MIDI-buffer playback. Physical playback and Windows execution are pending. The MusicXML importer treats cue notes as silent timing and offers explicit MIDI-key percussion as drum tracks. It does not infer percussion pitches from staff positions.

## R82 · Retrospective MIDI history and whole-performance takes

Reviewed the audio callback that writes the history ring, the control-thread reader and consumers that create retrospective clips and whole-performance takes. R69's device-disconnect cleanup and R80's transport pulse timing use different paths.

| ID | Finding and correction |
| --- | --- |
| R82-01 | The journal constructed an owning MIDI message before rejecting SysEx, allowing allocation and a large copy on the audio callback. It now checks borrowed bytes and copies only accepted channel messages. |
| R82-02 | A zero-sample callback could add notes at a sample that had not occurred. Empty callbacks leave history and recent-note status alone. |
| R82-03 | Overwriting some of several events at the same sample could leave a partial take marked complete. The reader checks the sample actually evicted, including equality at the window start. |
| R82-04 | After ring wrap, an intact window starting in a rest could be reported truncated merely because its first retained note came later. The eviction watermark distinguishes silence from data loss. |
| R82-05 | On a concurrent wrap, relaxed payload operations could allow a reader to validate the old sequence number while observing new fields. Payload publication and reads now synchronize with slot invalidation and revalidation. |
| R82-06 | A snapshot could combine timing from before audio reprepare with slot contents from the new history. Preparation and control-thread snapshots are serialized. Appending audio-block events does not take this lock. |
| R82-07 | The reader accepted the end sample inclusively, and the writer published sequence numbers mid-block. An event at offset zero of a new block could appear in the previous snapshot and be recorded again. The journal publishes sequence and sample progress at block end and snapshots use a half-open sample interval. |
| R82-08 | The recorder used an extra 100 ms of history to collect new events. Overflow confined to that already-consumed margin could flag the take as incomplete. The recorder now requests its exact sample cursor. |
| R82-09 | A long gap between recorder polls could silently lose events still present in the ring because its query used the retrospective 120-second time limit. Cursor-based recording reads all retained events since the last drain. The time limit still applies to user-requested retrospective clips. |
| R82-10 | Finishing a take read the sample clock again after draining MIDI. Audio arriving in between could extend the saved duration beyond the recorded data. Duration now ends at the drained boundary. |
| R82-11 | Retrospective note extraction ignored All Notes Off and All Sound Off. A recovered note could last until the take ended. The extractor closes the affected channel's keys at the recorded command sample. |
| R82-12 | Incremental recording reads reserved and scanned the entire retained ring on every poll. Readers now walk backward to their start boundary and return the matching events in chronological order. |
| R82-13 | Restarting audio during recording reset the sample clock underneath the take. Notes could disappear, and actions could acquire offsets from a different timeline. The recorder binds the take to one clock generation, saves its captured prefix, flags truncation and reports the interruption. |

Regression entry points are `testRetrospectiveMidiJournal`, the retrospective clip recovery checks in `testPerformanceSystem`, and the whole-performance recording/replay test. The ring fixtures cover same-sample overflow, wrap across silence, empty callbacks and channel-message round trips. Concurrency ordering was reviewed in source. Physical device timing and Windows execution are pending.

## R83 · Learned MIDI controls, switch edges and surface discovery

R79 reviewed physical Mackie faders. This pass follows ordinary learned note and CC messages into Surface, relative encoders, momentary Fill and controller discovery. Adjacent sweeps on the same endpoint, channel and CC still share an entry if all supported relative formats retain their direction. Separate controls, reversals and switch edges preserve input order. The queue is bounded at 2,048 runs per drain.

| ID | Finding and correction |
| --- | --- |
| R83-01 | A quick CC pad tap followed by release in the same drain could vanish before the toggle saw it. Down and up now survive separately. |
| R83-02 | Repeated values above the switch threshold in different drains could flip a toggle repeatedly during one physical press. The service tracks rising edges per input, channel and CC. |
| R83-03 | CC updates could merge across a different control or note, leaving a shared target at the wrong final value. Only adjacent compatible events merge. |
| R83-04 | A stepped relative encoder that reversed direction at an endpoint lost the inward detent when both movements occurred in one drain. Each directional run now applies in order with its own endpoint clamp. |
| R83-05 | Fill recording could lose a pedal press or release when threshold crossings were compressed to the last value. The fill handler now receives each threshold transition. |
| R83-06 | Surface discovery counted queued notes as additional knobs when a pad binding was listening. Discovery now counts only distinct CC controls. |
| R83-07 | Starting discovery cleared the entire pending queue, potentially discarding a live pad release. Existing entries are excluded from discovery and still dispatched normally. |
| R83-08 | Finishing discovery before the next UI drain could omit the last knob moved. Finish drains pending events before committing the layout. |
| R83-09 | Arming slot MIDI Learn or Quick Learn cleared pending input belonging to the previous assignment. Earlier events are now dispatched before arming. |
| R83-10 | Quick Learn armed its UI before enabling note capture. A pad pressed immediately could be lost on a layout with no learned notes. It now enables note capture in the same command. |

Regression fixtures cover a complete CC tap, repeated high values, stepped reversal at maximum, a fader and pad writing one target, discovery across a pending note release, and finishing with an undrained knob. Existing tests cover absolute pickup crossings, relative encoding formats and momentary fill.

Final Ubuntu verification for R81–R83 rebuilt the release standalone and passed 2,466 instrument-host service checks, 624 performance-engine checks, 309 rack-host checks and 10 focused web tests for MIDI pickup, MIDI Learn and the Surface editor. Windows runtime execution and physical hardware testing remain pending. No installer was built or installed.

## R84 · Pattern variations, clip ownership, Energy and step automation

The new assertions failed on Ubuntu before their respective corrections. The count groups multiple symptoms from the same cause. Windows shares these service, model and playback paths. No physical run forms part of this pass.

| ID | Reproduced failure | Correction |
| --- | --- | --- |
| R84-01 | Generating B from a kit with Energy and an applied groove lost the kit settings and groove identity. | Copy the authored pattern before varying its steps. |
| R84-02 | A zero-strength D added a hit. | At zero, preserve the authored steps and seed for B, C and D. |
| R84-03 | Regenerating the same B produced different probability rolls. | Keep a stable source identity for rolls while giving the editable lanes independent IDs. |
| R84-04 | Creating scene variations before pattern variations produced a second set of patterns. | Both commands use the source pattern ID for a new family. Existing family IDs remain valid. |
| R84-05 | Repeated scene generation grew the clip launcher and changed the clip IDs. | Persist each generated clip’s source and reuse the previous scene’s matching clip. A uniquely matched legacy clip is adopted. Renamed or ambiguous legacy clips are preserved and can remain alongside a newly identified clip on first regeneration. |
| R84-06 | Asking B to regenerate its scene family promoted B even when A still existed. | Resolve the authored scene first. If it has been removed, record the promoted scene as the new source. |
| R84-07 | Keeping an Energy donor hit changed its timing and could silence it through an old zero-probability edit on the previously empty step. | Materialize the compiled hit with its actual velocity, timing and length and fresh trigger settings. |
| R84-08 | Ratchets on one hit had different Energy thresholds. Keep could therefore save an entirely different roll. | Thin each written hit as a unit while retaining independent probability rolls for ordinary retriggers. |
| R84-09 | Removing a pattern left its deleted clips in scenes and follow targets. | Pattern, clip and looper removal use shared reference cleanup. |
| R84-10 | Rejected MIDI in the drum importer left a permanent backing file. | Parse the supplied bytes before storing the asset. |
| R84-11 | Deleting an Energy donor left its ID selected and prevented default midpoint generation. | Clear the deleted donor on each receiving pattern. |
| R84-12 | A rejected clip edit could change its name. A rejected lane edit could discard steps before reporting the error. | Stage the clip edit and validate lane targets before applying any grid change. |
| R84-13 | A stale scene picker could add a nonexistent clip to the saved scene. | Confirm that a clip still exists when adding it. Existing stale members can still be removed. |
| R84-14 | Replacing or deactivating a trigger left its stored lock firing at the old time. | Compile hidden locks against the current visible trigger and inherit its timing and mute state. |
| R84-15 | A note and its CC lock could fire on different loops at the same probability. | Linked events share the trigger’s decision, including the lane salt used during playback. |
| R84-16 | Halfway from the last automation value back to the first, the glide was still close to the last value. | Interpolate to the first point of the next loop at its actual position. |
| R84-17 | The end-of-block glide value reached a plug-in at sample zero. | Schedule the interpolated value at the final sample of its rendered window. |
| R84-18 | A variation seed with its high bit set became 1 after reopening. | Write an unsigned 32-bit seed in an integer wide enough to hold it and recover the bit pattern of legacy signed values. |
| R84-19 | Removing a pattern during a gesture overdub deleted the recording target. | Check the active gesture target before the first removal. |
| R84-20 | Removing a frozen clip deleted its private pattern even when another clip used it as a fill. | Check remaining clip, fill, donor and variation-source references before collecting a private pattern. |

Regression entry points include the variation and glide fixtures in the performance engine suite and `testVariationCommands`, `testPrivatePatternLifetime`, `testKeepDrumEnergy`, `testBuildDrums` and `testMidiBackingRoutes` in the instrument-host service suite.

## R85 · LINE steering, slides and song publication

| ID | Finding and correction |
| --- | --- |
| R85-01 | A steering key arriving later in a buffer transposed a LINE note at sample zero. The renderer now reads steering changes through the note's own sample offset. |
| R85-02 | MIDI All Notes Off on channel 1 cleared a steering key held on channel 2. Channel-wide releases now clear that channel's held and latched keys. |
| R85-03 | With latch enabled, releasing the most recently struck key made it override a key still held. Held keys now take priority. The last struck key supplies the fallback after all keys are lifted. |
| R85-04 | A synth slide's fixed duration could expire before a swung or nudged destination note. The overlap now uses the actual onset of the destination. |
| R85-05 | A portamento slide turned CC65 off before its destination note sounded. The destination attack now receives its slide time and portamento enable before note-on. |
| R85-06 | Stopping a portamento line had no way to turn off the CC65 it had enabled. The engine tracks ownership by clip, output stage, part and channel, and releases the controller at a stop or fill change. |
| R85-07 | The song-retirement counter was sampled before publishing the replacement and advanced in the middle of a callback. A callback could therefore still hold the retired song when the next edit reclaimed it. The publisher now records the retirement watermark after the swap. Every callback advances the watermark on exit. |

The first six cases have before/after MIDI or compiler regressions in `testLineSteeringAndSlide`. R85-07 was established by tracing the publisher and callback interleaving. The ordinary song-swap suite exercises playback continuity. A concurrent memory fault was not reproduced.

## R86 · Queued scene ownership

| ID | Finding and correction |
| --- | --- |
| R86-01 | A pending mixer-only scene could overwrite the mix after a newer replacement scene had landed. A replacement cancels the pending empty scene before scheduling its own recall. |
| R86-02 | Cancelling the last pending clip left a scene in the service queue, which could keep Soundcheck waiting. The scheduler reports the cancelled token. The service clears the matching scene, sequence and arrangement entries. |
| R86-03 | A full audio command queue could leave a scene listed as pending indefinitely. Scene launch now reports whether the queue accepted the request, before the service records the token. |

`testSceneQueueLifecycle` exercises the replacement, cancellation and full-queue paths using a running transport.

## R87 · Arpeggiator input, timing and chord playback

R71 covered changing the MIDI insert chain while notes were held. This pass covers the arp's own behavior while the insert stays in place.

| ID | Finding and correction |
| --- | --- |
| R87-01 | A key arriving after the grid could sound before it was pressed. The arp now renders up to the timestamp of each note or channel release before changing the held chord. |
| R87-02 | An attack with a gate shorter than the current buffer could overrun its release until the next callback. Gates, grid attacks and queued ratchets are processed in musical order within the same window. |
| R87-03 | A shared pitch disappeared when only one channel released it. In latch mode overlapping fingers could also prevent the next chord from replacing the old one. The arp now tracks outstanding presses by pitch and channel. |
| R87-04 | Turning latch off left an already released chord in the arp. The held set now discards parked pitches when latch is disabled. |
| R87-05 | All Notes Off passed through the arp without clearing the keys that drove it. The arp now clears that input channel's held and parked notes and passes the controller through. |
| R87-06 | Enabling the arp swallowed releases for notes it had already sent to the instrument while disabled. It now tracks those notes and forwards their releases on their original channels. |
| R87-07 | Combining As Played with interleaved octaves could start on the wrong key. Arrival order now applies to the key index after octave selection. |
| R87-08 | Chord mode gave every note the same velocity with the velocity lane set to As Played. Each voice now retains its input velocity, including its ratchets, unless a velocity step overrides it. |
| R87-09 | A twelve-note chord over four octaves exceeded the voice and retrigger limits. At the supported settings the bounded storage now accommodates all the voices and queued hits. The fixture checks 48 attacks on each of four ratchets. |
| R87-10 | The last hit of a swung four-hit ratchet could arrive after the next downbeat. Subdivisions now span the actual time between consecutive swung grid positions. |
| R87-11 | The same phrase rendered with 256-sample callbacks produced an extra attack at sample 23,999 that was absent in a single offline buffer. Rounding had placed the next beat inside the previous window. Grid, gate and ratchet comparisons now use the same fractional-sample tolerance. |
| R87-12 | Seeking forward between steps replayed queued ratchets from the old position. A discontinuity now releases sounding arp notes and clears their deadlines while preserving the held chord for the next grid point. |

`testArpeggiator` covers each case with synthetic MIDI, including a full-size offline block and the walk forecast. Physical playability remains a separate check.

## R88 · Keeping section-automated Energy

| ID | Finding and correction |
| --- | --- |
| R88-01 | During an arranger section's Energy change, Keep used the saved manual knob value. A donor hit audible at +100 could disappear from a new pattern named +0. Keep now reads the live compiled Energy once and uses it for both the notes and the pattern name. |

`testKeepDrumEnergy` sets the manual value to zero, drives the same live value used by section automation to +100 and checks the saved hit and name.

## R89 · Articulation maps and held triggers

| ID | Reproduced failure | Correction |
| --- | --- | --- |
| R89-01 | Assigning an articulation to a key that was already sounding swallowed its release. Removing a mapping while its trigger was held leaked the trigger release to the instrument. | Pair releases with captured presses for each channel and pitch, separately for live and sequenced input. |
| R89-02 | Filling one map's 32 entries disabled the following slot's entire map. | Apply the existing 32-entry limit per slot, matching the editor and saved model. |
| R89-03 | Repeatedly publishing an identical map from another thread let keyswitch triggers through as playable notes. | Compile the whole replacement on the control thread. The audio callback swaps complete maps when available and keeps using the current one while the publisher holds the lock. |
| R89-04 | An unreadable articulation entry caused every valid entry after it to disappear on reload. The same early exit existed in the editor command. | Skip the invalid row and retain later valid entries up to the existing per-slot limit in both paths. |

The before/after checks are in `testArticulationManager` and the performance-engine model round trip. The instrument-host service suite also sends an invalid row followed by a valid bank/program mapping through the normal editor command.

## R90 · External MIDI clock driving a sounding part

| ID | Reproduced failure | Correction |
| --- | --- | --- |
| R90-01 | The arp missed or repeated attacks against a MIDI master. Each audio callback had used the latest received pulse count as its start, even when several callbacks fit between two pulses or several pulses landed in one callback. | Keep the pulse-count position for display. Give the renderer consecutive windows anchored at the sample of Start, Continue or locate and adjust their speed from incoming pulse phase. |

The R80 checks for incoming tempo, timeout, Start, Stop and Song Position still apply. The new `testExternalClock` regression routes timestamped MIDI into an arp at 48 kHz. With a start offset of 113 samples and a 120 BPM master, it checks the same five attacks to within one sample in 250-sample and 4,096-sample buffers.
